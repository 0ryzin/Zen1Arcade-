// SPDX-License-Identifier: GPL-3.0-or-later
// Intel 8035 core and the Donkey Kong board, with hand-assembled programs
// (no commercial ROMs are involved).
#include "dk_analog.hpp"
#include "dkong.hpp"
#include "i8035.hpp"
#include "zen1_test.hpp"

#include <zen1/emu/games.hpp>

#include <cstdlib>
#include <memory>

#include <algorithm>
#include <cmath>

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

TEST("MCS-48: MOVX uses the value in R0/R1 as the external address, not internal RAM it points to") {
    // MOV R0,#0x20 ; MOV @R0,#0x99 (internal RAM 0x20 = 0x99, a decoy) ; MOVX A,@R0 ; OUTL P1,A ;
    // MOV R1,#0x05 ; MOV A,#0x77 ; MOVX @R1,A ; JMP $
    std::vector<std::uint8_t> rom = {0xB8, 0x20, 0xB0, 0x99, 0x80, 0x39, 0xB9, 0x05, 0x23, 0x77, 0x91, 0x04, 0x0B};
    mcs48::I8035 c;
    std::uint8_t readAt = 0xff, p1 = 0, writeAt = 0, written = 0;
    c.io.movxRead = [&](std::uint8_t off) { readAt = off; return static_cast<std::uint8_t>(0x40 + off); };
    c.io.movxWrite = [&](std::uint8_t off, std::uint8_t v) { writeAt = off; written = v; };
    c.io.p1Write = [&](std::uint8_t v) { p1 = v; };
    c.setRom(rom.data(), rom.size());
    c.reset();
    for (int i = 0; i < 20; ++i) c.step();
    CHECK_EQ(readAt, 0x20);
    CHECK_EQ(p1, 0x60);
    CHECK_EQ(writeAt, 0x05);
    CHECK_EQ(written, 0x77);
}

TEST("MCS-48: the timer flag and the timer interrupt are separate (an overflow while TCNTI is off is not kept)") {
    // Intel MCS-48 manual / MAME mcs48: overflow always sets TF (tested and cleared by JTF), but the
    // timer interrupt request is only latched while EN TCNTI is in force, and taking the interrupt
    // does not clear TF.
    std::vector<std::uint8_t> rom(0x100, 0);
    // Overflow with TCNTI disabled, then EN TCNTI: no interrupt may follow, but JTF must still see TF.
    const std::uint8_t p[] = {0x23, 0xFF, 0x62, 0x55,          // 0: timer = 0xFF, start
                              0xBA, 0x30, 0xEA, 0x06,          // 4: MOV R2,#0x30 ; 6: DJNZ R2,6  (> 32 cycles: overflow)
                              0x65,                            // 8: STOP TCNT
                              0x25,                            // 9: EN TCNTI (no interrupt must follow)
                              0xBA, 0x30, 0xEA, 0x0C,          // a: MOV R2,#0x30 ; c: DJNZ R2,c
                              0x16, 0x13,                      // e: JTF 0x13
                              0x04, 0x10,                      // 10: JMP 0x10 (TF lost: stay here)
                              0x00,
                              0x23, 0x55, 0x39,                // 13: MOV A,#0x55; OUTL P1,A
                              0x04, 0x16};                     // 16: JMP 0x16
    std::copy(std::begin(p), std::end(p), rom.begin());
    mcs48::I8035 c;
    std::vector<std::uint8_t> writes;
    c.io.p1Write = [&](std::uint8_t v) { writes.push_back(v); };
    c.setRom(rom.data(), rom.size());
    c.reset();
    for (int i = 0; i < 600; ++i) c.step();
    CHECK(!c.inInterrupt());                        // no interrupt was taken for the old overflow
    CHECK_EQ(writes.back(), 0x55);                  // but TF was still set for JTF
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

TEST("Donkey Kong: T0/T1 read latch 6H bits 5/4 inverted, IN2 bit 6 is P2 bit 4 inverted") {
    // MAME's dkong2b_audio wires T0/T1 to latch8 bit5_q_r/bit4_q_r (the /Q outputs) and IN2 bit 6
    // to virtual_p2 bit4_q_r. The 8035 program only sees these through the inversion: with the
    // latch idle (0) both test pins read 1, which is "no gorilla fall / no barrel-jump sound".
    emu::RegionMap r;
    r["maincpu"].assign(0x5000, 0);
    r["soundcpu"].assign(0x1800, 0);
    r["gfx1"].assign(0x1000, 0);
    r["gfx2"].assign(0x2000, 0);
    r["proms"].assign(0x300, 0);
    const std::uint8_t z[] = {0x18, 0xFE};   // JR $
    std::copy(std::begin(z), std::end(z), r["maincpu"].begin());
    // CLR A; JNT0 +; ORL A,#1; +: JNT1 +; ORL A,#2; +: OUTL P1,A; MOV A,#0xEF; OUTL P2,A; JMP 0
    const std::uint8_t s[] = {0x27, 0x26, 0x05, 0x43, 0x01, 0x46, 0x09, 0x43, 0x02, 0x39, 0x23, 0xEF, 0x3A, 0x04, 0x00};
    std::copy(std::begin(s), std::end(s), r["soundcpu"].begin());
    emu::GameInfo gi = dkong::moduleGames()[0];
    dkong::DkongMachine m(gi, std::move(r));
    m.runFrame();
    CHECK_EQ(m.dacValue(), 3);                       // latch idle: T0 = T1 = 1
    CHECK_EQ(m.read(0x7d00) & 0x40, 0x40);           // P2 bit 4 written 0: IN2 bit 6 reads 1
    m.write(0x7d05, 1);                              // barrel jump / prize sound select
    m.write(0x7d04, 1);                              // gorilla falling
    m.runFrame();
    CHECK_EQ(m.dacValue(), 0);
}

// ---- the analogue sound circuits (no ROMs involved) ----
namespace {
using dkong::DkAnalog;

std::vector<double> render(DkAnalog& a, int samples) {
    std::vector<double> o;
    for (int i = 0; i < samples; ++i) o.push_back(a.step());
    return o;
}
double rmsOf(const std::vector<double>& v, int from, int to) {
    double s = 0;
    for (int i = from; i < to; ++i) s += v[i] * v[i];
    return std::sqrt(s / (to - from));
}
double peakOf(const std::vector<double>& v) {
    double p = 0;
    for (double x : v) p = std::max(p, std::fabs(x));
    return p;
}
double pitchOf(const std::vector<double>& v, int from, int to) {   // zero crossings -> Hz
    int n = 0;
    for (int i = from + 1; i < to; ++i) n += (v[i - 1] < 0) != (v[i] < 0);
    return n / 2.0 / ((to - from) / DkAnalog::kRate);
}
}  // namespace

TEST("Donkey Kong analogue: idle board is silent and the power-on thump is already settled") {
    DkAnalog a;
    auto o = render(a, 48000);
    CHECK(rmsOf(o, 0, 48000) < 0.002);
}

TEST("Donkey Kong analogue: the circuit voicing is the class default, the recording voicing is opt-in") {
    DkAnalog a;
    CHECK(!a.recordingVoicing());
    a.setRecordingVoicing(true);
    CHECK(a.recordingVoicing());
}

TEST("Donkey Kong analogue: recording voicing keeps pitch, is brighter and louder, and stays inside full scale") {
    // Same notes, same timing: only tone and level change.
    auto note = [](bool voiced) {
        DkAnalog a;
        a.setRecordingVoicing(voiced);
        a.setDischarge(true);
        std::vector<double> o;
        for (int i = 0; i < 48000; ++i) {
            a.setDac(static_cast<std::uint8_t>(((i / (48000 / 440 / 2)) % 2) ? 0x80 : 0x00));
            o.push_back(a.step());
        }
        return o;
    };
    const auto plain = note(false), voiced = note(true);
    const double hz = pitchOf(voiced, 24000, 48000);
    CHECK(hz > 430 && hz < 460);
    CHECK(rmsOf(voiced, 24000, 48000) > rmsOf(plain, 24000, 48000) * 1.5);   // the recording is louder
    CHECK(peakOf(voiced) < 1.0);

    // A stomp through the voiced path is still a decaying low burst and never clips.
    DkAnalog s;
    s.setRecordingVoicing(true);
    s.setStomp(true);
    auto o = render(s, 48000);
    CHECK(rmsOf(o, 0, 4800) > 0.1);
    CHECK(rmsOf(o, 43200, 48000) < rmsOf(o, 0, 4800) * 0.1);
    CHECK(peakOf(o) < 1.0);
}

TEST("Donkey Kong analogue: idle board is also silent in recording voicing (no thump when switched on)") {
    DkAnalog a;
    a.setRecordingVoicing(true);
    auto o = render(a, 48000);
    CHECK(rmsOf(o, 0, 48000) < 0.002);
}

TEST("Donkey Kong analogue: stomp is a decaying low burst") {
    DkAnalog a;
    a.setStomp(true);
    auto o = render(a, 48000);
    CHECK(rmsOf(o, 0, 4800) > 0.05);                              // clearly audible at the start
    CHECK(rmsOf(o, 43200, 48000) < rmsOf(o, 0, 4800) * 0.1);      // the envelope has died away
    const double hz = pitchOf(o, 0, 14400);
    CHECK(hz > 90 && hz < 170);
    CHECK(peakOf(o) < 1.0);
}

TEST("Donkey Kong analogue: jump is the 555 tone near its 47 nF/27k/47k frequency, then decays") {
    // f = 1.44 / ((R1 + 2 R2) C) = 303 Hz with the control voltage at its top.
    DkAnalog a;
    a.setJump(true);
    auto o = render(a, 48000);
    const double hz = pitchOf(o, 4800, 14400);
    CHECK(hz > 230 && hz < 320);
    CHECK(rmsOf(o, 40000, 48000) < rmsOf(o, 0, 4800) * 0.1);
}

TEST("Donkey Kong analogue: walk gives a short click while its input is held") {
    DkAnalog a;
    a.setWalk(true);
    auto o = render(a, 24000);
    CHECK(rmsOf(o, 0, 4800) > 0.02);
    CHECK(rmsOf(o, 14400, 24000) < 0.002);
}

TEST("Donkey Kong analogue: DAC is linear to 0x40 and carries a 440 Hz note") {
    auto stepPeak = [](int code) {
        DkAnalog a;
        a.setDischarge(true);   // P2 bit 7 high: the DAC passes
        a.setDac(static_cast<std::uint8_t>(code));
        return peakOf(render(a, 4800));
    };
    const double p1 = stepPeak(0x10), p2 = stepPeak(0x20), p3 = stepPeak(0x40);
    CHECK(std::fabs(p2 / p1 - 2.0) < 0.1);
    CHECK(std::fabs(p3 / p2 - 2.0) < 0.1);

    DkAnalog a;
    a.setDischarge(true);
    std::vector<double> o;
    for (int i = 0; i < 48000; ++i) {
        a.setDac(static_cast<std::uint8_t>(((i / (48000 / 440 / 2)) % 2) ? 0x80 : 0x00));
        o.push_back(a.step());
    }
    const double hz = pitchOf(o, 24000, 48000);
    CHECK(hz > 430 && hz < 460);
    CHECK(peakOf(o) < 1.0);
}

TEST("Donkey Kong analogue: releasing P2 bit 7 lets the DAC output decay") {
    DkAnalog a;
    a.setDischarge(true);
    a.setDac(0x80);
    render(a, 2400);
    a.setDischarge(false);
    auto o = render(a, 26400);
    CHECK(rmsOf(o, 0, 480) > rmsOf(o, 4800, 12000));
    CHECK(rmsOf(o, 4800, 12000) > rmsOf(o, 12000, 26400));
}

TEST("Donkey Kong analogue: reset returns the circuits to silence") {
    DkAnalog a;
    a.setStomp(true);
    a.setJump(true);
    render(a, 24000);
    a.reset();
    auto o = render(a, 4800);
    CHECK(rmsOf(o, 0, 4800) < 0.002);
    for (double x : o) CHECK(std::isfinite(x));
}

// ---- the real game (opt-in) ----
// The ROM set is copyrighted and is never part of this repository. Point ZEN1_DKONG_ROMS at the
// folder holding dkong.zip to run this against the real game; without it the test is skipped.
TEST("Donkey Kong (real ROM set, optional): boots, takes a coin, plays, jumps, climbs and clears the stage") {
    const char* dir = std::getenv("ZEN1_DKONG_ROMS");
    if (!dir) return;
    std::string err;
    auto mp = emu::createMachine("dkong", dir, &err);
    CHECK(mp != nullptr);
    if (!mp) return;
    auto* m = dynamic_cast<dkong::DkongMachine*>(mp.get());
    CHECK(m != nullptr);
    if (!m) return;
    const auto& w = m->workRam();
    int f = 0;
    std::vector<std::int16_t> audio;
    long audioSamples = 0;
    auto step = [&](bool right, bool left, bool up, bool jump) {
        emu::CabinetInput c{};
        auto& p = c.player[0];
        p.right = right; p.left = left; p.up = up; p.button[0] = jump;
        p.coin = f >= 120 && f < 123;
        p.start = f >= 200 && f < 203;
        m->setInput(c);
        m->runFrame();
        audio.clear();
        m->takeAudio(audio);
        audioSamples += static_cast<long>(audio.size());
        ++f;
    };
    auto run = [&](int n, bool r, bool l, bool u, bool j) { for (int i = 0; i < n; ++i) step(r, l, u, j); };

    while (!(w[0x200] == 1 && f > 300) && f < 4000) step(false, false, false, false);   // coin, start, intro
    CHECK(w[0x200] == 1);                  // Mario is alive: the game started
    CHECK_EQ(w[0x228], 3);                 // three lives
    CHECK_EQ(w[0x227], 1);                 // the 25 m girders
    run(60, false, false, false, false);

    const int x0 = w[0x203];               // walking moves Mario in both directions
    run(30, true, false, false, false);
    const int x1 = w[0x203];
    run(30, false, true, false, false);
    CHECK(x1 > x0 + 10);
    CHECK(w[0x203] < x1 - 10);

    const int yFloor = w[0x205];           // a jump rises and lands back on the girder
    run(3, false, false, false, true);
    int yMin = yFloor;
    for (int i = 0; i < 40; ++i) { step(false, false, false, false); yMin = std::min(yMin, static_cast<int>(w[0x205])); }
    CHECK(yMin < yFloor - 8);
    CHECK_EQ(static_cast<int>(w[0x205]), yFloor);

    while (w[0x203] < 202) step(true, false, false, false);   // the full ladder at x = 202 lifts Mario a girder
    const int yBefore = w[0x205];
    run(12, false, false, true, false);
    run(120, false, false, true, false);
    CHECK(static_cast<int>(w[0x205]) < yBefore - 18);

    // The game's own stage-clear code: put Mario next to Pauline and let it run. Level 1 goes from
    // the girders (1) to the rivets (4).
    for (int i = 0; i < 400 && w[0x227] == 1; ++i) {
        if (w[0x200] == 1) { m->write(0x6203, 100); m->write(0x6205, 40); }
        step(false, false, false, false);
    }
    CHECK_EQ(w[0x227], 4);
    run(300, false, false, false, false);
    CHECK_EQ(w[0x200], 1);
    CHECK(audioSamples > 2L * 48000 * f / 61 - 400);   // sound was produced every frame
}
