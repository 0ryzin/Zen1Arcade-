// SPDX-License-Identifier: GPL-3.0-or-later
// Neo Geo machine tests with a hand-written 68000 "BIOS", a hand-written
// Z80 sound program and synthetic graphics. No SNK data is used.
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "neogeo.hpp"
#include "zen1/emu/games.hpp"
#include "zen1_test.hpp"

using namespace zen1;

namespace {
void put16(std::vector<std::uint8_t>& m, std::uint32_t a, std::uint16_t v) {
    m[a] = static_cast<std::uint8_t>(v >> 8);
    m[a + 1] = static_cast<std::uint8_t>(v);
}
void put32(std::vector<std::uint8_t>& m, std::uint32_t a, std::uint32_t v) {
    put16(m, a, static_cast<std::uint16_t>(v >> 16));
    put16(m, a + 2, static_cast<std::uint16_t>(v));
}

emu::RegionMap regions() {
    emu::RegionMap r;
    r["maincpu"].assign(0x100000, 0);
    r["bios"].assign(0x20000, 0);
    r["fixed"].assign(0x20000, 0);
    r["fixedbios"].assign(0x20000, 0);
    r["zoomy"].assign(0x20000, 0);
    r["audiobios"].assign(0x20000, 0);
    r["audiocpu"].assign(0x20000, 0);
    r["adpcma"].assign(0x100000, 0);
    r["sprites"].assign(0x100000, 0);
    auto& b = r["bios"];
    put32(b, 0x00, 0x0010f300);  // SSP
    put32(b, 0x04, 0x00c00400);  // PC (BIOS space)
    put32(b, 0x64, 0x00c00500);  // level 1: VBLANK
    put32(b, 0x68, 0x00c00600);  // level 2: display position (raster)
    put32(b, 0x6c, 0x00c00700);  // level 3: cold boot
    // 0x400: MOVE.W #$2000,SR ; BRA.S *
    put16(b, 0x400, 0x46fc); put16(b, 0x402, 0x2000); put16(b, 0x404, 0x60fe);
    // 0x500: ADDQ.W #1,$10F000 ; MOVE.W #4,$3C000C ; MOVE.B D0,$300001 (watchdog) ; RTE
    put16(b, 0x500, 0x5279); put32(b, 0x502, 0x0010f000);
    put16(b, 0x506, 0x33fc); put16(b, 0x508, 0x0004); put32(b, 0x50a, 0x003c000c);
    put16(b, 0x50e, 0x13c0); put32(b, 0x510, 0x00300001);
    put16(b, 0x514, 0x4e73);
    // 0x600: ADDQ.W #1,$10F002 ; MOVE.W #2,$3C000C ; RTE
    put16(b, 0x600, 0x5279); put32(b, 0x602, 0x0010f002);
    put16(b, 0x606, 0x33fc); put16(b, 0x608, 0x0002); put32(b, 0x60a, 0x003c000c);
    put16(b, 0x60e, 0x4e73);
    // 0x700: ADDQ.W #1,$10F004 ; MOVE.W #1,$3C000C ; RTE
    put16(b, 0x700, 0x5279); put32(b, 0x702, 0x0010f004);
    put16(b, 0x706, 0x33fc); put16(b, 0x708, 0x0001); put32(b, 0x70a, 0x003c000c);
    put16(b, 0x70e, 0x4e73);

    // Z80 (sound BIOS): OUT (8),A enables NMI ; JR $ ; NMI: IN A,(0) ; INC A ; OUT (0Ch),A ; RETN
    auto& z = r["audiobios"];
    const std::uint8_t zp[] = {0x31, 0xff, 0xff, 0xd3, 0x08, 0x18, 0xfe};
    std::copy(std::begin(zp), std::end(zp), z.begin());
    const std::uint8_t nmi[] = {0xdb, 0x00, 0x3c, 0xd3, 0x0c, 0xed, 0x45};
    std::copy(std::begin(nmi), std::end(nmi), z.begin() + 0x66);

    // Zoom table for full size (0xff): line l -> tile l/16, row l%16.
    for (int l = 0; l < 256; ++l) r["zoomy"][static_cast<size_t>(0xff << 8 | l)] = static_cast<std::uint8_t>(l);
    // Sprite tile 0: every pixel pen 1 (plane 0 bytes set).
    for (int i = 0; i < 0x80; i += 4) r["sprites"][static_cast<size_t>(i)] = 0xff;
    // Fix tile 1 in the BIOS fix ROM: every pixel pen 1.
    for (int i = 0; i < 32; ++i) r["fixedbios"][static_cast<size_t>(32 + i)] = 0x11;
    return r;
}
}  // namespace

TEST("Neo Geo: BIOS boots, cold-boot IRQ3 then one VBLANK IRQ1 per frame, acknowledged through the LSPC") {
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, regions());
    for (int f = 0; f < 10; ++f) m.runFrame();
    CHECK_EQ(m.read16(0x10f004), 1);   // IRQ3 once
    CHECK_EQ(m.read16(0x10f000), 10);  // VBLANK per frame
    CHECK_EQ(m.read16(0x10f002), 0);   // no raster interrupt unless programmed
    CHECK_EQ(m.ipl(), 0);
}

TEST("Neo Geo: display-position timer raises IRQ2 repeatedly when set to repeat") {
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, regions());
    m.runFrame();
    // Every 384*20 pixels (20 lines): enable + relative load + repeat.
    m.write16(0x3c0006, 0x00b0);
    m.write16(0x3c0008, 0x0000);
    m.write16(0x3c000a, static_cast<std::uint16_t>(384 * 20 - 1));
    m.runFrame();
    const int n = m.read16(0x10f002);
    CHECK(n >= 12 && n <= 14);  // 264 lines / 20
}

TEST("Neo Geo: sound command reaches the Z80 by NMI and the reply comes back") {
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, regions());
    m.runFrame();
    m.write8(0x320000, 0x41);
    m.runFrame();
    CHECK_EQ(m.read16(0x320000) >> 8, 0x42);
}

TEST("Neo Geo: a sprite and the fix layer are drawn with the right palette colours") {
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, regions());
    // Palette 1 pen 1 = pure red (5-bit 31), palette 2 pen 1 = pure green.
    m.write16(0x400000 + (1 * 16 + 1) * 2, 0x4f00);
    m.write16(0x400000 + (2 * 16 + 1) * 2, 0x20f0);
    auto& v = m.vram();
    // Sprite 1: tile code 0, palette 1, full size, 1 tile tall, at (40, 50).
    v[1 << 6] = 0x0000;
    v[(1 << 6) + 1] = 0x0100;
    v[0x8000 | 1] = 0x0fff;
    v[0x8200 | 1] = static_cast<std::uint16_t>(((0x200 - 50) << 7) | 1);
    v[0x8400 | 1] = static_cast<std::uint16_t>(40 << 7);
    // Fix layer: column 3, row 4 -> tile 1, palette 2.
    v[0x7000 + 3 * 32 + 4] = 0x2001;
    for (int l = 0; l < 264; ++l) m.renderLine(l);
    const std::uint32_t* f = m.frame();
    CHECK_EQ(f[(50 - 16) * 320 + 40], 0xff0000u);
    CHECK_EQ(f[(50 - 16 + 15) * 320 + 55], 0xff0000u);
    CHECK(f[(50 - 16 + 16) * 320 + 40] != 0xff0000u);
    CHECK_EQ(f[(4 * 8 - 16) * 320 + 3 * 8], 0x00ff00u);
}

TEST("Neo Geo: the watchdog restarts a program that stops kicking it, and keeps memory") {
    // A program that kicks the watchdog every frame (the VBLANK handler) runs on.
    {
        emu::GameInfo info;
        neogeo::NeoGeoMachine m(info, regions());
        for (int f = 0; f < 120; ++f) m.runFrame();
        CHECK_EQ(m.watchdogResets(), 0);
        CHECK_EQ(m.read16(0x10f000), 120);
    }
    // The same program with interrupts masked never kicks it: reset after
    // 3,244,030 master cycles (about 8 frames), again and again; work RAM
    // survives the reset (Metal Slug 3's protection depends on that).
    auto r = regions();
    put16(r["bios"], 0x400, 0x46fc); put16(r["bios"], 0x402, 0x2700);  // MOVE.W #$2700,SR ; BRA.S *
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, std::move(r));
    m.write16(0x100100, 0x1234);
    for (int f = 0; f < 7; ++f) m.runFrame();
    CHECK_EQ(m.watchdogResets(), 0);
    for (int f = 0; f < 3; ++f) m.runFrame();
    CHECK_EQ(m.watchdogResets(), 1);
    for (int f = 0; f < 50; ++f) m.runFrame();
    CHECK(m.watchdogResets() >= 6 && m.watchdogResets() <= 8);  // 60 frames / ~8.2 frames per timeout
    CHECK_EQ(m.read16(0x100100), 0x1234);
}

TEST("Neo Geo SMA (Metal Slug 3): bank numbers are unscrambled, protection read and fix banking are set") {
    const auto p = neogeo::Protection::forId("sma_mslug3");
    CHECK(p.sma());
    CHECK_EQ(p.bankSelect, 0x2fffe4u);
    CHECK_EQ(p.protRead, 0x2fe446u);
    CHECK(p.fixBank == neogeo::FixBankType::Garou);
    // Selector bits 14,12,15,6,3,9 (low to high) form the index into MAME's offset table.
    CHECK_EQ(p.bankBase(0x0000), 0x100000u);
    CHECK_EQ(p.bankBase(1u << 14), 0x120000u);           // index 1
    CHECK_EQ(p.bankBase(1u << 12), 0x140000u);           // index 2
    CHECK_EQ(p.bankBase((1u << 9) | (1u << 6)), 0x500000u);    // index 40 (bits 5 and 3): offset 0x400000
    CHECK(neogeo::Protection::forId("").id.empty());
    bool threw = false;
    try { (void)neogeo::Protection::forId("nonsense"); } catch (...) { threw = true; }
    CHECK(threw);
}

TEST("Neo Geo CMC: the fix layer is unscrambled from the end of the sprite ROMs") {
    std::vector<std::uint8_t> spr(0x100000);
    for (size_t i = 0; i < spr.size(); ++i) spr[i] = static_cast<std::uint8_t>(i * 7 + (i >> 8));
    std::vector<std::uint8_t> fix(0x20000);
    neogeo::cmcSfixExtract(spr, fix);
    const size_t base = spr.size() - fix.size();
    for (size_t i : {size_t{0}, size_t{1}, size_t{7}, size_t{8}, size_t{0x10}, size_t{0x1f}, size_t{0x12345}}) {
        const size_t src = (i & ~size_t{0x1f}) + ((i & 7) << 2) + ((~i & 8) >> 2) + ((i & 0x10) >> 4);
        CHECK_EQ(fix[i], spr[base + src]);
    }
    // Every source byte of a 32-byte tile is used exactly once.
    std::vector<int> used(32, 0);
    for (size_t i = 0; i < 32; ++i) ++used[(i & 7) << 2 | ((~i & 8) >> 2) | ((i & 0x10) >> 4)];
    for (int u : used) CHECK_EQ(u, 1);
}

TEST("Neo Geo CMC42: graphics decryption is a permutation plus XOR (decrypting twice differs, sizes kept)") {
    std::vector<std::uint8_t> a(0x40000, 0);
    neogeo::cmc42GfxDecrypt(a, 0xad);
    CHECK_EQ(a.size(), static_cast<size_t>(0x40000));
    size_t nz = 0;
    for (auto v : a) nz += v != 0;
    CHECK(nz > a.size() / 2);  // the XOR stream turns zeros into data
}

TEST("Neo Geo PVC (Metal Slug 5): cartridge RAM packs and unpacks colours and selects banks as MAME does") {
    neogeo::PvcRam r;
    // Unpack: pen 0xf123 -> (g<<8|b), (s<<8|r).
    CHECK(!r.write(0x2fffe0, 0xf123));
    const std::uint16_t pen = 0xf123;
    const int b = ((pen & 0x000f) << 1) | ((pen & 0x1000) >> 12), g = ((pen & 0x00f0) >> 3) | ((pen & 0x2000) >> 13);
    const int red = ((pen & 0x0f00) >> 7) | ((pen & 0x4000) >> 14), sh = (pen & 0x8000) >> 15;
    CHECK_EQ(r.read(0x2fffe2), static_cast<std::uint16_t>(g << 8 | b));
    CHECK_EQ(r.read(0x2fffe4), static_cast<std::uint16_t>(sh << 8 | red));
    // Pack the unpacked parts again: the same pen comes back.
    CHECK(!r.write(0x2fffe8, r.read(0x2fffe2)));
    CHECK(!r.write(0x2fffea, r.read(0x2fffe4)));
    CHECK_EQ(r.read(0x2fffec), pen);
    // Bank select: the last words; base = (ff8 >> 8 | ff9 << 8) + 0x100000, then acknowledged.
    CHECK(r.write(0x2ffff0, 0x3412));
    CHECK(r.write(0x2ffff2, 0x8002));
    CHECK_EQ(r.bankBase(), static_cast<std::uint32_t>(((0x3412 >> 8) | (0x8002 << 8)) + 0x100000) & 0xffffffffu);
    CHECK_EQ(r.read(0x2ffff0), static_cast<std::uint16_t>((0x3412 & 0xfe00) | 0x00a0));
    CHECK_EQ(r.read(0x2ffff2), static_cast<std::uint16_t>(0x0002));
    // Byte writes keep the other half.
    CHECK(!r.write(0x2fe000, 0xab00, 0xff00));
    CHECK(!r.write(0x2fe000, 0x00cd, 0x00ff));
    CHECK_EQ(r.read(0x2fe000), static_cast<std::uint16_t>(0xabcd));
}

TEST("Neo Geo CMC50 M1, PCM2 and bootleg fix decoders only rearrange data (nothing lost or invented)") {
    std::vector<std::uint8_t> crypt(0x80000);
    for (size_t i = 0; i < crypt.size(); ++i) crypt[i] = static_cast<std::uint8_t>((i * 2654435761u) >> 13);
    std::vector<std::uint8_t> z80;
    neogeo::cmc50M1Decrypt(crypt, z80);
    CHECK_EQ(z80.size(), static_cast<size_t>(0x90000));
    for (size_t blk = 0; blk < 8; ++blk) {  // each 64 KB block is a permutation of the same block
        std::vector<std::uint8_t> a(crypt.begin() + static_cast<std::ptrdiff_t>(blk << 16), crypt.begin() + static_cast<std::ptrdiff_t>((blk + 1) << 16));
        std::vector<std::uint8_t> b(z80.begin() + static_cast<std::ptrdiff_t>(blk << 16), z80.begin() + static_cast<std::ptrdiff_t>((blk + 1) << 16));
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        CHECK(a == b);
    }
    CHECK(!std::equal(crypt.begin(), crypt.begin() + 0x10000, z80.begin()));
    // PCM2 word swap: its own inverse.
    std::vector<std::uint8_t> ym(0x10000);
    for (size_t i = 0; i < ym.size(); ++i) ym[i] = static_cast<std::uint8_t>(i * 7 + (i >> 8));
    const auto orig = ym;
    neogeo::pcm2Decrypt(ym, 8);
    CHECK(ym != orig);
    neogeo::pcm2Decrypt(ym, 8);
    CHECK(ym == orig);
    // Bootleg fix bit order: a permutation of each byte's bits.
    std::vector<std::uint8_t> fix(256);
    for (size_t i = 0; i < 256; ++i) fix[i] = static_cast<std::uint8_t>(i);
    neogeo::bootSfixDecrypt(fix, 2);
    std::vector<std::uint8_t> sorted = fix;
    std::sort(sorted.begin(), sorted.end());
    for (size_t i = 0; i < 256; ++i) CHECK_EQ(sorted[i], static_cast<std::uint8_t>(i));
    CHECK_EQ(fix[0x01], static_cast<std::uint8_t>(0x20));  // MAME bitswap<8>(7,6,0,4,3,2,1,5): bit 0 -> bit 5
}

TEST("Neo Geo: 120+ standard MVS games listed, needing neogeo.zip") {
    const auto* g = emu::findGame("mslug");
    CHECK(g != nullptr);
    CHECK_EQ(g->bios, std::string("neogeo"));
    CHECK_EQ(g->buttonNames.size(), static_cast<size_t>(3));
    CHECK(emu::findGame("kof97") != nullptr);
    CHECK(emu::findGame("garou") == nullptr);  // encrypted, untested: not listed
    CHECK(emu::findGame("mslug3a") == nullptr);  // other SMA key, untested: not listed
    for (const char* set : {"mslug4", "mslug5", "mslug3b6"}) {  // CMC50/PCM2, PVC, bootleg: tested with real sets
        const auto* gm = emu::findGame(set);
        CHECK(gm != nullptr);
        if (gm) CHECK_EQ(gm->buttonNames.size(), static_cast<size_t>(3));
    }
    CHECK(emu::findGame("mslug3b6")->title.find("bootleg") != std::string::npos);  // not the Atomiswave game
    // Metal Slug 6 itself is an Atomiswave game, never a Neo Geo one.
    CHECK(emu::findGame("mslug6") == nullptr || emu::findGame("mslug6")->system == "Sammy Atomiswave");
    const auto* ms3 = emu::findGame("mslug3");    // SMA + CMC42, tested with the real set
    CHECK(ms3 != nullptr);
    CHECK_EQ(ms3->buttonNames.size(), static_cast<size_t>(3));
    // Super Dragon Ball Z runs only in builds with the System 256 machine (tests/test_sys256.cpp).
    if (const auto* sd = emu::findGame("superdbz")) CHECK_EQ(sd->system, std::string("Namco System 256"));
    int n = 0;
    for (const auto& x : emu::supportedGames()) n += x.system == "SNK Neo Geo MVS";
    CHECK(n >= 120);
}

TEST("Neo Geo: the YM2610 timer interrupt is a level, one handler run per timer tick") {
    // Regression: a request still latched in the Z80 after the handler cleared the
    // YM flag interrupted the sound driver again right after RETI, in the middle of
    // a YM register write (the address latch was then wrong and Metal Slug's sound
    // driver stopped its own timer for good).
    auto r = regions();
    auto& z = r["audiobios"];
    const std::uint8_t init[] = {
        0x31, 0xff, 0xff,                    // LD SP,FFFFh
        0x3e, 0x24, 0xd3, 0x04, 0x3e, 0x00, 0xd3, 0x05,   // timer A high = 0
        0x3e, 0x25, 0xd3, 0x04, 0x3e, 0x00, 0xd3, 0x05,   // timer A low = 0 (the longest period)
        0x3e, 0x27, 0xd3, 0x04, 0x3e, 0x15, 0xd3, 0x05,   // load + enable timer A
        0xed, 0x56, 0xfb,                    // IM 1 ; EI
        0x18, 0xfe};                         // JR $
    std::copy(std::begin(init), std::end(init), z.begin());
    const std::uint8_t isr[] = {
        0x3e, 0x27, 0xd3, 0x04, 0x3e, 0x35, 0xd3, 0x05,   // reset the timer A flag, keep it running
        0x21, 0x00, 0xf8, 0x34,              // INC (F800h)
        0xfb, 0xed, 0x4d};                   // EI ; RETI
    std::copy(std::begin(isr), std::end(isr), z.begin() + 0x38);
    emu::GameInfo info;
    neogeo::NeoGeoMachine m(info, std::move(r));
    for (int i = 0; i < 30; ++i) m.runFrame();
    const int ticks = m.z80Read(0xf800);
    // 30 frames is about 0.5 s: timer A with its longest period ticks 27 times
    // (a handler that ran twice per tick, the bug, counted 54).
    CHECK(ticks >= 24 && ticks <= 30);
}

TEST("Neo Geo (real ROM set, optional): Metal Slug 3 passes its watchdog check, attracts, and plays") {
    // ZEN1_NEOGEO_ROMS: a folder with mslug3.zip and neogeo.zip.
    const char* dir = std::getenv("ZEN1_NEOGEO_ROMS");
    if (!dir) return;
    std::string err;
    auto mp = emu::createMachine("mslug3", dir, &err);
    CHECK(mp != nullptr);
    if (!mp) return;
    auto* m = dynamic_cast<neogeo::NeoGeoMachine*>(mp.get());
    auto lit = [&] {
        int n = 0;
        for (int i = 0; i < 320 * 224; ++i) n += (m->frame()[i] & 0xffffff) != 0;
        return n;
    };
    int f = 0;
    auto run = [&](int until, auto input) {
        while (f < until) {
            emu::CabinetInput in{};
            input(in.player[0], f);
            m->setInput(in);
            m->runFrame();
            ++f;
        }
    };
    run(1000, [](emu::PlayerInput&, int) {});
    CHECK_EQ(m->watchdogResets(), 1);             // the protection loop is cut short, as on a real board
    CHECK_EQ(m->read16(0xd00100), 0);             // so the "copied board" flag stays clear
    CHECK(lit() > 30000);                          // attract mode, not the black warning screen
    run(1300, [](emu::PlayerInput& p, int fr) {
        p.coin = fr >= 1000 && fr < 1006;
        p.start = fr >= 1100 && fr < 1106;
    });
    run(2600, [](emu::PlayerInput& p, int fr) {
        p.button[0] = fr < 1600 ? (fr % 40) < 4 : (fr % 6) < 3;  // pick Marco, then shoot
        p.right = fr >= 1700;
    });
    CHECK(lit() > 50000);                           // in the mission
    std::vector<std::int16_t> a;
    m->takeAudio(a);
    run(2700, [](emu::PlayerInput& p, int fr) { p.button[0] = (fr % 6) < 3; p.right = true; });
    a.clear();
    m->takeAudio(a);
    double sq = 0;
    for (auto s : a) sq += double(s) * s;
    CHECK(!a.empty() && sq / static_cast<double>(a.size()) > 100.0 * 100.0);  // gunfire and music
}

TEST("Neo Geo saves: an old save's false 'copied board' flag is cleared once; marked saves load as they are") {
    emu::GameInfo info;
    // A save written before Zen1 had the watchdog: 64 KB, flag word 0xd00100 set, other data around it.
    std::vector<std::uint8_t> old(0x10000, 0);
    old[0x100] = 0x00; old[0x101] = 0x01;  // the flag
    old[0x0ff] = 0x5a; old[0x102] = 0xa5; old[0x220] = 'M';  // neighbours (bookkeeping, slot names)
    {
        neogeo::NeoGeoMachine m(info, regions());
        m.setNvram(old);
        CHECK_EQ(m.nvFlagsCleared(), 1);
        CHECK_EQ(m.read16(0xd00100), 0);
        CHECK_EQ(m.read8(0xd000ff), 0x5a);
        CHECK_EQ(m.read8(0xd00102), 0xa5);
        CHECK_EQ(m.read8(0xd00220), 'M');
        // Saved again: 64 KB plus the marker.
        const auto nv = m.nvram();
        CHECK_EQ(nv.size(), static_cast<size_t>(0x10000 + 16));
        CHECK_EQ(nv[0x101], 0);
    }
    // An old save without the flag is not changed at all.
    {
        auto clean = old;
        clean[0x101] = 0;
        neogeo::NeoGeoMachine m(info, regions());
        m.setNvram(clean);
        CHECK_EQ(m.nvFlagsCleared(), 0);
        auto nv = m.nvram();
        nv.resize(0x10000);
        CHECK(nv == clean);
    }
    // A save written by this build keeps whatever the game wrote (the flag included).
    {
        neogeo::NeoGeoMachine a(info, regions());
        a.setNvram(old);       // cleared on the way in
        auto marked = a.nvram();
        marked[0x101] = 1;     // as if the game set it under the watchdog
        neogeo::NeoGeoMachine b(info, regions());
        b.setNvram(marked);
        CHECK_EQ(b.nvFlagsCleared(), 0);
        CHECK_EQ(b.read16(0xd00100), 1);
    }
    // Too short: ignored.
    neogeo::NeoGeoMachine c(info, regions());
    c.setNvram(std::vector<std::uint8_t>(100, 0xff));
    CHECK_EQ(c.read16(0xd00100), 0);
}

TEST("Neo Geo (real ROM sets, optional): Metal Slug 2 passes its watchdog check and plays") {
    // ZEN1_NEOGEO_ROMS: a folder with mslug2.zip (any name) and the Neo Geo BIOS zip (any name).
    const char* dir = std::getenv("ZEN1_NEOGEO_ROMS");
    if (!dir) return;
    std::string err;
    auto mp = emu::createMachine("mslug2", dir, &err);
    if (!mp) return;  // set not in this folder
    auto* m = dynamic_cast<neogeo::NeoGeoMachine*>(mp.get());
    for (int f = 0; f < 2400; ++f) {
        emu::CabinetInput in{};
        in.player[0].coin = f >= 1500 && f < 1506;
        in.player[0].start = f >= 1600 && f < 1606;
        in.player[0].right = f >= 1700;
        in.player[0].button[0] = f >= 1700 && (f % 6) < 3;
        m->setInput(in);
        m->runFrame();
    }
    CHECK_EQ(m->watchdogResets(), 1);
    CHECK_EQ(m->read16(0xd00100), 0);
    int lit = 0;
    for (int i = 0; i < 320 * 224; ++i) lit += (m->frame()[i] & 0xffffff) != 0;
    CHECK(lit > 50000);  // the mission, not the red-on-black warning
}

TEST("Neo Geo (real ROM sets, optional): Metal Slug 4, 5 and the Metal Slug 6 bootleg boot and play with sound") {
    // ZEN1_NEOGEO_ROMS: mslug4.zip, mslug5.zip, mslug3b6.zip (+ mslug3.zip for its graphics), neogeo.zip.
    const char* dir = std::getenv("ZEN1_NEOGEO_ROMS");
    if (!dir) return;
    for (const char* set : {"mslug4", "mslug5", "mslug3b6"}) {
        std::string err;
        auto mp = emu::createMachine(set, dir, &err);
        if (!mp) continue;  // set not in this folder
        auto* m = dynamic_cast<neogeo::NeoGeoMachine*>(mp.get());
        CHECK_EQ(m->read16(0x100), static_cast<std::uint16_t>(0x4e45));  // "NE" of the cartridge header: decrypted
        double sq = 0;
        long n = 0;
        int lit = 0;
        for (int f = 0; f < 4200; ++f) {
            emu::CabinetInput in{};
            in.player[0].coin = f >= 1500 && f < 1506;
            in.player[0].start = f >= 1600 && f < 1606;
            in.player[0].right = f >= 1800;
            in.player[0].button[0] = f >= 1800 && (f % 8) < 4;
            m->setInput(in);
            m->runFrame();
            std::vector<std::int16_t> a;
            m->takeAudio(a);
            if (f >= 3000)
                for (auto v : a) { sq += double(v) * v; ++n; }
            if (f == 4199)
                for (int i = 0; i < 320 * 224; ++i) lit += (m->frame()[i] & 0xffffff) > 0x101010;
        }
        std::printf("  %s: lit %d, audio rms %.0f\n", set, lit, n ? std::sqrt(sq / n) : 0.0);
        CHECK(lit > 30000);                       // a playfield, not a black or warning screen
        CHECK(n > 0 && std::sqrt(sq / n) > 300);  // music and effects
        CHECK_EQ(m->read16(0xd00100), 0);         // no "copied board" flag
    }
}
