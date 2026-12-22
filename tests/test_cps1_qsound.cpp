// SPDX-License-Identifier: GPL-3.0-or-later
// CPS-1 QSound board tests: Kabuki decryption, EEPROM in byte mode and the shared memory between the
// 68000 and the encrypted Z80, with hand-written code. No Capcom data is used.
#include "cps1.hpp"
#include "zen1/emu/games.hpp"
#include "zen1_test.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

using namespace zen1;

namespace {

// The byte that decrypts to `want` (what Capcom's ROM would hold).
std::uint8_t encryptByte(std::uint8_t want, const cps1::KabukiKey& k, int select) {
    for (int v = 0; v < 256; ++v)
        if (cps1::kabukiDecodeByte(static_cast<std::uint8_t>(v), k, select) == want) return static_cast<std::uint8_t>(v);
    return 0;
}

void put16(std::vector<std::uint8_t>& m, std::uint32_t a, std::uint16_t v) {
    m[a] = static_cast<std::uint8_t>(v >> 8);
    m[a + 1] = static_cast<std::uint8_t>(v);
}
void put32(std::vector<std::uint8_t>& m, std::uint32_t a, std::uint32_t v) {
    put16(m, a, static_cast<std::uint16_t>(v >> 16));
    put16(m, a + 2, static_cast<std::uint16_t>(v));
}

// A sound ROM whose program is `code` with, for each byte, whether it is an instruction fetch.
struct Op { std::uint8_t v; bool fetch; };
emu::RegionMap regions(const cps1::KabukiKey& k, const std::vector<Op>& code) {
    emu::RegionMap r;
    r["maincpu"].assign(0x400000, 0);
    r["gfx"].assign(0x400000, 0);
    r["audiocpu"].assign(0x28000, 0);
    r["qsound"].assign(0x10000, 0);
    put32(r["maincpu"], 0, 0xff8000);
    put32(r["maincpu"], 4, 0x400);
    put16(r["maincpu"], 0x400, 0x60fe);  // bra.s self
    for (size_t i = 0; i < code.size(); ++i) {
        const int a = static_cast<int>(i);
        r["audiocpu"][i] = encryptByte(code[i].v, k, code[i].fetch ? cps1::kabukiOpcodeSelect(a, k) : cps1::kabukiDataSelect(a, k));
    }
    return r;
}

}  // namespace

TEST("CPS-1 QSound: Kabuki is one-to-one for every key and address") {
    for (const char* set : {"wof", "dino", "punisher", "slammast"}) {
        const auto* g = cps1::findGameDef(set);
        CHECK(g != nullptr && g->qsound && g->kabuki.set());
        for (int a : {0, 1, 0x1fc0, 0x3333, 0x7fff}) {
            std::vector<bool> seen(256);
            for (int v = 0; v < 256; ++v)
                seen[cps1::kabukiDecodeByte(static_cast<std::uint8_t>(v), g->kabuki, cps1::kabukiOpcodeSelect(a, g->kabuki))] = true;
            CHECK(std::count(seen.begin(), seen.end(), true) == 256);
        }
    }
}

TEST("CPS-1 QSound: the encrypted Z80 program runs and answers the 68000 through shared memory") {
    for (const char* set : {"wof", "dino", "punisher", "slammast", "mbombrd"}) {
        const auto* g = cps1::findGameDef(set);
        // ld a,($c010) / inc a / ld ($f020),a / ld ix,$c100 / ld (ix+5),$5a / jr start
        const std::vector<Op> code = {{0x3a, true}, {0x10, false}, {0xc0, false}, {0x3c, true}, {0x32, true}, {0x20, false}, {0xf0, false},
                                      {0xdd, true}, {0x21, true}, {0x00, false}, {0xc1, false}, {0xdd, true}, {0x36, true}, {0x05, false},
                                      {0x5a, false}, {0x18, true}, {0xef, false}};
        cps1::Cps1Machine m(*g, regions(g->kabuki, code));
        m.write16(0xf18000 + 0x10 * 2, 0x0041, 0x00ff);  // the 68000's word address = the Z80's byte address
        m.runFrame();
        CHECK_EQ(int(m.read16(0xf1e000 + 0x20 * 2)), 0xff42);
        CHECK_EQ(int(m.read16(0xf18000 + 0x105 * 2)), 0xff5a);
        std::vector<std::int16_t> audio;
        m.takeAudio(audio);
        CHECK(audio.size() > 700);  // 24 kHz stereo, one frame
    }
}

TEST("CPS-1 QSound: the byte-wide EEPROM keeps what the game writes") {
    const auto* g = cps1::findGameDef("dino");
    cps1::Cps1Machine m(*g, regions(g->kabuki, {{0x76, true}}));
    auto line = [&](int cs, int clk, int di) { m.write16(0xf1c006, static_cast<std::uint16_t>((cs << 7) | (clk << 6) | di), 0x00ff); };
    auto bits = [&](unsigned v, int n) { for (int i = n - 1; i >= 0; --i) { line(1, 0, (v >> i) & 1); line(1, 1, (v >> i) & 1); } };
    auto stop = [&] { line(0, 0, 0); };
    stop(); bits(0b1'00'1100000, 10); stop();                  // write enable
    bits((0b1'01u << 15) | (0x45u << 8) | 0xa7u, 18); stop();  // write A7 to byte 45h
    bits((0b1'10u << 7) | 0x45u, 10);                          // read it back
    unsigned v = 0;
    for (int i = 0; i < 8; ++i) { line(1, 0, 0); line(1, 1, 0); v = (v << 1) | (m.read16(0xf1c006) & 1u); }
    CHECK_EQ(int(v), 0xa7);
    CHECK_EQ(int(m.nvram().size()), 128);
    CHECK_EQ(int(m.nvram()[0x45]), 0xa7);
    cps1::Cps1Machine again(*g, regions(g->kabuki, {{0x76, true}}));
    again.setNvram(m.nvram());
    CHECK(again.nvram() == m.nvram());
}

TEST("CPS-1 QSound: only the games whose program checks it see the sound ROM") {
    const auto* s = cps1::findGameDef("slammast");
    auto r = regions(s->kabuki, {{0x76, true}});
    const int raw = r["audiocpu"][0];
    cps1::Cps1Machine m(*s, r);
    CHECK_EQ(int(m.read16(0xf00000)), 0xff00 | raw);  // still encrypted, as on the board
    const auto* d = cps1::findGameDef("dino");
    cps1::Cps1Machine n(*d, regions(d->kabuki, {{0x76, true}}));
    CHECK_EQ(int(n.read16(0xf00000)), 0);
}

// With the user's own ROM sets: ZEN1_CPS1Q_ROMS=folder. Never part of the repository.
TEST("CPS-1 QSound: real games, when their files are given (ZEN1_CPS1Q_ROMS)") {
    const char* dir = std::getenv("ZEN1_CPS1Q_ROMS");
    if (!dir) return;
    for (const char* set : {"wof", "dino", "punisher", "slammast", "mbombrd"}) {
        if (!emu::missingRomFiles(set, dir).empty()) continue;
        std::string err;
        auto m = emu::createMachine(set, dir, &err);
        CHECK(m != nullptr);
        std::vector<std::int16_t> a;
        for (int i = 0; i < 1800; ++i) m->runFrame();
        m->takeAudio(a);
        const auto v = m->video();
        std::vector<std::uint32_t> px(m->frame(), m->frame() + v.width * v.height);
        std::sort(px.begin(), px.end());
        CHECK(std::unique(px.begin(), px.end()) - px.begin() > 16);
        CHECK(std::any_of(a.begin(), a.end(), [](std::int16_t s) { return s > 500; }));
    }
}
