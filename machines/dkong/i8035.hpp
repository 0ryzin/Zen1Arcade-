// SPDX-License-Identifier: GPL-3.0-or-later
//
// Intel MCS-48 family CPU (8035/8039 without internal ROM, 8048 compatible
// instruction set), written for Zen1 from Intel's MCS-48 User's Manual:
// the full instruction set, the 64-byte register file with two banks and the
// 8-level stack, the timer/counter, the external and timer interrupts, the
// quasi-bidirectional ports P1/P2, BUS, and the MOVX external data space.
// Donkey Kong's sound CPU is an 8035 running at 6 MHz (one machine cycle is
// 15 clocks).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace zen1::mcs48 {

class I8035 {
public:
    struct Io {
        std::function<std::uint8_t(std::uint8_t)> movxRead;        // MOVX A,@Rr (also INS A,BUS when busRead is unset)
        std::function<void(std::uint8_t, std::uint8_t)> movxWrite; // MOVX @Rr,A
        std::function<std::uint8_t()> busRead;                     // INS A,BUS
        std::function<void(std::uint8_t)> busWrite;                // OUTL BUS,A
        std::function<std::uint8_t()> p1Read, p2Read;              // IN A,P1 / IN A,P2: the pin levels
        std::function<void(std::uint8_t)> p1Write, p2Write;        // every change of the port latches
        std::function<bool()> t0, t1;                              // test pins
    };
    Io io;

    // Program memory (external ROM for the 8035). Reads past the end give 0xFF.
    void setRom(const std::uint8_t* rom, std::size_t size) { rom_ = rom; romSize_ = size; }

    void reset();
    int step();                       // runs one instruction (or takes an interrupt); machine cycles used
    void setIrq(bool asserted) { irq_ = asserted; }  // /INT pin, level triggered

    // State, for tests and debugging.
    std::uint16_t pc() const { return pc_; }
    std::uint8_t a() const { return a_; }
    std::uint8_t reg(int r) const { return ram_[static_cast<std::size_t>(bank_ * 24 + r)]; }
    std::uint8_t ram(int addr) const { return ram_[static_cast<std::size_t>(addr & 0x3f)]; }
    bool carry() const { return cy_; }
    bool aux() const { return ac_; }
    std::uint8_t timer() const { return timer_; }
    std::uint8_t p1Latch() const { return p1_; }
    std::uint8_t p2Latch() const { return p2_; }
    bool inInterrupt() const { return inIrq_; }
    std::uint64_t cycles() const { return cycles_; }

private:
    std::uint8_t fetch() { return rd(pc_++ & 0xfff); }
    std::uint8_t rd(std::uint16_t addr) const { return addr < romSize_ ? rom_[addr] : 0xff; }
    std::uint8_t& r(int n) { return ram_[static_cast<std::size_t>(bank_ * 24 + n)]; }
    std::uint8_t& ind(int n) { return ram_[r(n) & 0x3f]; }
    std::uint8_t psw() const;
    void setPsw(std::uint8_t v);
    void push();
    void pop(bool restorePsw);
    void add(std::uint8_t v, bool withCarry);
    void jumpPage(bool cond);
    void tick(int cycles);
    void takeInterrupt(std::uint16_t vector);
    void overflow() { tf_ = true; if (tcntiEn_) timerIrqPending_ = true; }
    void writeP1(std::uint8_t v) { p1_ = v; if (io.p1Write) io.p1Write(v); }
    void writeP2(std::uint8_t v) { p2_ = v; if (io.p2Write) io.p2Write(v); }

    const std::uint8_t* rom_ = nullptr;
    std::size_t romSize_ = 0;
    std::uint8_t ram_[64]{};
    std::uint16_t pc_ = 0;
    std::uint8_t a_ = 0;
    bool cy_ = false, ac_ = false, f0_ = false, f1_ = false;
    int bank_ = 0;          // register bank (0: R0-R7 at 0, 1: at 24)
    int sp_ = 0;
    int mb_ = 0;            // A11 for JMP/CALL
    std::uint8_t p1_ = 0xff, p2_ = 0xff, bus_ = 0xff;
    std::uint8_t exp_[4] = {0xf, 0xf, 0xf, 0xf};  // 8243 expander ports P4-P7
    std::uint8_t timer_ = 0;
    int prescale_ = 0;
    bool timerOn_ = false, counterOn_ = false, tf_ = false;
    bool timerIrqPending_ = false;   // overflow latched only while TCNTI is enabled (separate from TF)
    bool irqEn_ = false, tcntiEn_ = false, inIrq_ = false, irq_ = false;
    bool t1Prev_ = true;
    std::uint64_t cycles_ = 0;
    int used_ = 0;
};

}  // namespace zen1::mcs48
