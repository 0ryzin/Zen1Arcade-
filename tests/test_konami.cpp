// SPDX-License-Identifier: GPL-3.0-or-later
// Konami boards on Galaxian video hardware (Frogger, Scramble, Super Cobra), with hand-written Z80
// programs for both CPUs. No Konami data is used.
#include "galaxian.hpp"
#include "zen1/emu/games.hpp"
#include "zen1_test.hpp"

#include <algorithm>
#include <cstdlib>

using namespace zen1;
using galaxian::Board;

namespace {

void put(std::vector<std::uint8_t>& m, size_t at, std::initializer_list<int> b) {
    for (int v : b) m[at++] = static_cast<std::uint8_t>(v);
}
std::uint8_t swap01(int v) { return static_cast<std::uint8_t>((v & 0xfc) | ((v & 1) << 1) | ((v >> 1) & 1)); }

// Main program: sound latch = 0x55, then a falling edge on bit 3 of the sound control; then
// it copies what the panel port shows to RAM, for ever.
// Sound program: on the interrupt, reads the latch through AY 1 port A and plays a tone if it is 0x55.
emu::RegionMap regions(Board b) {
    emu::RegionMap r;
    r["maincpu"].assign(b == Board::SuperCobra ? 0x8000 : 0x4000, 0);
    r["audiocpu"].assign(0x2000, 0);
    r["gfx1"].assign(0x1000, 0);
    r["proms"].assign(0x20, 0);
    const int ppi0 = b == Board::Frogger ? 0xe000 : b == Board::Scramble ? 0x8100 : 0x9800;
    const int ppi1 = b == Board::Frogger ? 0xd000 : b == Board::Scramble ? 0x8200 : 0xa000;
    const int step = b == Board::Frogger ? 2 : 1;
    const int ram = b == Board::Scramble ? 0x4000 : 0x8000;
    auto lo = [](int v) { return v & 0xff; };
    auto hi = [](int v) { return v >> 8; };
    auto& m = r["maincpu"];
    size_t at = 0;
    auto emit = [&](std::initializer_list<int> v) { put(m, at, v); at += v.size(); };
    auto store = [&](int a, int v) { emit({0x3e, v, 0x32, lo(a), hi(a)}); };
    store(ppi0 + 3 * step, 0x9b);  // all inputs
    store(ppi1 + 3 * step, 0x88);  // A, B out; C high half in, low half out
    emit({0x06, 0, 0x10, 0xfe});   // ld b,0 / djnz: let the sound CPU set itself up
    store(ppi1, 0x55);
    store(ppi1 + step, 0x08);
    store(ppi1 + step, 0x00);
    const int loop = static_cast<int>(at);
    for (int port = 0; port < 3; ++port) emit({0x3a, lo(ppi0 + port * step), hi(ppi0), 0x32, port, hi(ram)});
    emit({0xc3, lo(loop), hi(loop)});

    auto& s = r["audiocpu"];
    const int addr = b == Board::Frogger ? 0x80 : 0x40, data = b == Board::Frogger ? 0x40 : 0x80;
    // im 1 / ld sp,ram+0x3ff / ei / halt / jr
    put(s, 0, {0xed, 0x56, 0x31, 0xff, b == Board::Frogger ? 0x43 : 0x83, 0xfb, 0x76, 0x18, 0xfd});
    size_t sa = 0x38;
    auto out = [&](int port, int v) { put(s, sa, {0x3e, v, 0xd3, port}); sa += 4; };
    out(addr, 14);
    put(s, sa, {0xdb, data, 0xfe, 0x55, 0xc0}); sa += 5;  // in a,(data) / cp 55h / ret nz
    out(addr, 0); out(data, 0x80);   // about 440 Hz
    out(addr, 7); out(data, 0x3e);   // channel A tone
    out(addr, 8); out(data, 0x0f);
    put(s, sa, {0xfb, 0xc9});
    if (b == Board::Frogger)
        for (size_t i = 0; i < 0x800; ++i) s[i] = swap01(s[i]);
    r["proms"][3] = 0x07;                                    // colour 0, pen 3: red
    r["proms"][4 * 4 + 3] = 0x38;                            // colour 4, pen 3: green
    for (size_t i = 0; i < 8; ++i) r["gfx1"][8 + i] = r["gfx1"][0x800 + 8 + i] = 0xff;
    return r;
}

emu::GameInfo info(int buttons) { emu::GameInfo i; i.buttons = buttons; i.rotation = 90; return i; }

}  // namespace

TEST("Konami boards: the sound CPU gets the latch and plays, at the right pitch") {
    for (Board b : {Board::Frogger, Board::Scramble, Board::SuperCobra}) {
        galaxian::GalaxianMachine m(info(2), regions(b), {0xff, 0, 0}, b);
        for (int i = 0; i < 10; ++i) m.runFrame();
        std::vector<std::int16_t> a;
        m.takeAudio(a);
        a.clear();
        for (int i = 0; i < 61; ++i) m.runFrame();
        m.takeAudio(a);
        const int top = *std::max_element(a.begin(), a.end());
        CHECK(top > 1000);
        int edges = 0;
        for (size_t i = 2; i < a.size(); i += 2) edges += a[i] > top / 2 && a[i - 2] <= top / 2;
        // 1.789772 MHz / 16 / 0x80 = 873.9 Hz
        const double hz = edges / (static_cast<double>(a.size()) / 2.0 / 48000.0);
        CHECK(hz > 868 && hz < 880);
    }
}

TEST("Konami boards: stick, buttons, coins and starts reach the port chip") {
    for (Board b : {Board::Frogger, Board::Scramble, Board::SuperCobra}) {
        const std::uint16_t ram = b == Board::Scramble ? 0x4000 : 0x8000;
        galaxian::GalaxianMachine m(info(b == Board::Frogger ? 0 : 2), regions(b), {0xff, 0x01, 0x02}, b);
        emu::CabinetInput in;
        m.setInput(in);
        m.runFrame();
        CHECK_EQ(int(m.read(ram)), 0xff);
        CHECK_EQ(int(m.read(ram + 1)), 0xfd);  // DIP bits as given, the rest released
        CHECK_EQ(int(m.read(ram + 2)), 0xf3);
        in.player[0].up = in.player[0].right = in.player[0].coin = in.player[0].start = true;
        in.player[0].button[0] = in.player[0].button[1] = true;
        m.setInput(in);
        m.runFrame();
        CHECK_EQ(int(m.read(ram)), b == Board::Frogger ? 0x6f : 0x65);
        CHECK_EQ(int(m.read(ram + 1)), 0x7d);
        CHECK_EQ(int(m.read(ram + 2)), 0xe3);
    }
}

TEST("Scramble: the protection chip answers through both ports") {
    galaxian::KonamiIo io(Board::Scramble, std::vector<std::uint8_t>(0x2000, 0));
    io.setInputs(0xff, 0xff, 0xff);
    io.ppiWrite(0, 3, 0x9b);
    io.ppiWrite(1, 3, 0x88);
    for (int v : {0x8, 0x2, 0x9}) io.ppiWrite(1, 2, static_cast<std::uint8_t>(v));  // (8 + 1) << 4
    CHECK_EQ(int(io.ppiRead(1, 2) & 0xf0), 0x90);
    CHECK_EQ(int(io.ppiRead(0, 2) & 0xa0), 0x00);
    io.ppiWrite(1, 2, 0x6);
    CHECK_EQ(int(io.ppiRead(1, 2) & 0xf0), 0x10);
    CHECK_EQ(int(io.ppiRead(0, 2) & 0xa0), 0xa0);
}

TEST("Frogger: blue river, swapped scroll nibbles and colour lines") {
    galaxian::GalaxianMachine m(info(0), regions(Board::Frogger), {0xff, 0, 0}, Board::Frogger);
    m.render();
    CHECK_EQ(m.frame()[100 * 256 + 5], 0x000047u);
    CHECK_EQ(m.frame()[100 * 256 + 200], 0u);
    m.write(0xa800 + 2 * 32 + 5, 1);
    m.render();
    CHECK_EQ(m.frame()[5 * 8], static_cast<std::uint32_t>(0x21 + 0x47 + 0x97) << 16);
    m.write(0xb000 + 5 * 2 + 1, 1);  // colour 1 -> 4
    m.render();
    CHECK_EQ(m.frame()[5 * 8], static_cast<std::uint32_t>(0x21 + 0x47 + 0x97) << 8);
    m.write(0xb000 + 5 * 2, 0x80);   // 0x80 means 8 lines
    m.render();
    CHECK_EQ(m.frame()[5 * 8], 0x000047u);
}

TEST("Konami boards are in the game list") {
    CHECK_EQ(emu::findGame("frogger")->joystick, std::string("4-way"));
    CHECK_EQ(emu::findGame("scramble")->buttons, 2);
    CHECK_EQ(emu::findGame("scobras")->parent, std::string("scobra"));
}

// With the user's own ROM sets: ZEN1_KONAMI_ROMS=folder. Never part of the repository.
TEST("Konami boards: real games, when their files are given (ZEN1_KONAMI_ROMS)") {
    const char* dir = std::getenv("ZEN1_KONAMI_ROMS");
    if (!dir) return;
    for (const char* set : {"frogger", "scramble", "scobra"}) {
        if (!emu::missingRomFiles(set, dir).empty()) continue;
        std::string err;
        auto m = emu::createMachine(set, dir, &err);
        CHECK(m != nullptr);
        for (int i = 0; i < 900; ++i) m->runFrame();
        std::vector<std::uint32_t> px(m->frame(), m->frame() + 256 * 224);
        std::sort(px.begin(), px.end());
        CHECK(std::unique(px.begin(), px.end()) - px.begin() > 4);
    }
}
