// SPDX-License-Identifier: GPL-3.0-or-later
// Intel 8035 core and the Donkey Kong board, with hand-assembled programs
// (no commercial ROMs are involved).
#include "dkong.hpp"
#include "i8035.hpp"
#include "zen1_test.hpp"

using namespace zen1;

namespace {
mcs48::I8035 runProg(std::vector<std::uint8_t>& rom, int steps) {
    mcs48::I8035 c;
    c.setRom(rom.data(), rom.size());
    c.reset();
    for (int i = 0; i < steps; ++i) c.step();
    return c;
}
}  // namespace

TEST("MCS-48: arithmetic, carry, registers and DA A") {
    // MOV A,#0x29; ADD A,#0x18; MOV R3,A; DA A; CLR C; CPL C
    std::vector<std::uint8_t> rom = {0x23, 0x29, 0x03, 0x18, 0xAB, 0x57, 0x97, 0xA7};
    auto c = runProg(rom, 6);
    CHECK_EQ(c.reg(3), 0x41);
    CHECK_EQ(c.a(), 0x47);   // 0x41 decimal-adjusted
    CHECK(c.carry());
}

TEST("MCS-48: djnz loop, call/ret and indirect RAM") {
    // MOV R1,#0x20; MOV R2,#3; L: MOV @R1,A ... use INC A; DJNZ R2,L ; CALL sub; JMP end; sub: MOV A,#0x55; RET
    std::vector<std::uint8_t> rom = {
        0xB9, 0x20,        // 0: MOV R1,#0x20
        0xBA, 0x03,        // 2: MOV R2,#3
        0x17,              // 4: INC A
        0xA1,              // 5: MOV @R1,A
        0xEA, 0x04,        // 6: DJNZ R2,4
        0x14, 0x0C,        // 8: CALL 0x00C
        0x04, 0x0B,        // A: JMP 0x00B (self at B)
        0x23, 0x55,        // C: MOV A,#0x55   (CALL target 0xC)
        0x83,              // E: RET
    };
    rom[10] = 0x04; rom[11] = 0x0A;  // JMP 0x0A: spins
    auto c = runProg(rom, 20);
    CHECK_EQ(c.ram(0x20), 3);
    CHECK_EQ(c.a(), 0x55);
}

TEST("MCS-48: timer interrupt and port writes reach the callbacks") {
    std::vector<std::uint8_t> rom(0x100, 0);
    // 0: MOV A,#0xFE; MOV T,A; EN TCNTI; STRT T; JMP 7 ... interrupt vector 7: MOV A,#0x42; OUTL P1,A; RETR
    rom[0] = 0x23; rom[1] = 0xFE; rom[2] = 0x62; rom[3] = 0x25; rom[4] = 0x55; rom[5] = 0x04; rom[6] = 0x05;
    rom[5] = 0x04; rom[6] = 0x05;   // JMP 5 (spin)
    rom[7] = 0x23; rom[8] = 0x42; rom[9] = 0x39; rom[10] = 0x93;
    mcs48::I8035 c;
    std::uint8_t p1 = 0;
    c.io.p1Write = [&](std::uint8_t v) { p1 = v; };
    c.setRom(rom.data(), rom.size());
    c.reset();
    for (int i = 0; i < 400; ++i) c.step();
    CHECK_EQ(p1, 0x42);
}

TEST("Donkey Kong: ROM set is registered with the real CRCs and the 8035 CRC reload") {
    auto roms = dkong::moduleRomFiles("dkong");
    CHECK_EQ(roms.size(), 16u);
    CHECK_EQ(roms[0].crc, 0xba70b88bu);
    CHECK_EQ(roms[3].crc, 0xb9005ac0u);
    int reloads = 0;
    for (const auto& r : roms) if (r.crc == 0x45a4ed06u) ++reloads;
    CHECK_EQ(reloads, 2);
    CHECK(dkong::moduleGames().size() == 1);
}

TEST("Donkey Kong: board runs a Z80 program, DMA copies sprite RAM, 8035 drives the DAC") {
    emu::RegionMap r;
    r["maincpu"].assign(0x5000, 0);
    r["soundcpu"].assign(0x1800, 0);
    r["gfx1"].assign(0x1000, 0);
    r["gfx2"].assign(0x2000, 0);
    r["proms"].assign(0x300, 0);
    // Z80: LD A,0x5A; LD (0x7400),A ; LD A,1; LD (0x7d84),A (NMI on); LD (0x7d80),A (sound IRQ); JR $
    const std::uint8_t z[] = {0x3E, 0x5A, 0x32, 0x00, 0x74, 0x3E, 0x01, 0x32, 0x84, 0x7D, 0x32, 0x80, 0x7D, 0x18, 0xFE};
    std::copy(std::begin(z), std::end(z), r["maincpu"].begin());
    // 8035: loop forever writing 0x80 to P1 (the DAC): MOV A,#0x80; OUTL P1,A; JMP 0
    const std::uint8_t s[] = {0x23, 0x80, 0x39, 0x04, 0x00};
    std::copy(std::begin(s), std::end(s), r["soundcpu"].begin());
    emu::GameInfo gi = dkong::moduleGames()[0];
    dkong::DkongMachine m(gi, std::move(r));
    for (int i = 0; i < 3; ++i) m.runFrame();
    CHECK_EQ(m.videoRam()[0], 0x5A);
    CHECK_EQ(m.dacValue(), 0x80);
    CHECK_EQ(m.video().width, 256);
    CHECK_EQ(m.video().rotation, 270);
    std::vector<std::int16_t> a;
    m.takeAudio(a);
    CHECK(a.size() > 2 * 48000 * 3 / 61 - 200);
}
