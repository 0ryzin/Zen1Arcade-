// SPDX-License-Identifier: GPL-3.0-or-later
#include "i8035.hpp"

namespace zen1::mcs48 {

void I8035::reset() {
    for (auto& b : ram_) b = 0;
    pc_ = 0; a_ = 0;
    cy_ = ac_ = f0_ = f1_ = false;
    bank_ = 0; sp_ = 0; mb_ = 0;
    bus_ = 0xff;
    for (auto& e : exp_) e = 0xf;
    timer_ = 0; prescale_ = 0;
    timerOn_ = counterOn_ = tf_ = timerIrqPending_ = false;
    irqEn_ = tcntiEn_ = inIrq_ = false;
    t1Prev_ = io.t1 ? io.t1() : true;
    cycles_ = 0;
    writeP1(0xff);
    writeP2(0xff);
}

std::uint8_t I8035::psw() const {
    return static_cast<std::uint8_t>((cy_ ? 0x80 : 0) | (ac_ ? 0x40 : 0) | (f0_ ? 0x20 : 0) | (bank_ ? 0x10 : 0) | 0x08 | (sp_ & 7));
}

void I8035::setPsw(std::uint8_t v) {
    cy_ = v & 0x80; ac_ = v & 0x40; f0_ = v & 0x20;
    bank_ = (v & 0x10) ? 1 : 0;
    sp_ = v & 7;
}

void I8035::push() {
    ram_[static_cast<std::size_t>(8 + sp_ * 2)] = static_cast<std::uint8_t>(pc_ & 0xff);
    ram_[static_cast<std::size_t>(9 + sp_ * 2)] = static_cast<std::uint8_t>(((pc_ >> 8) & 0x0f) | (psw() & 0xf0));
    sp_ = (sp_ + 1) & 7;
}

void I8035::pop(bool restorePsw) {
    sp_ = (sp_ - 1) & 7;
    const std::uint8_t hi = ram_[static_cast<std::size_t>(9 + sp_ * 2)];
    pc_ = static_cast<std::uint16_t>(ram_[static_cast<std::size_t>(8 + sp_ * 2)] | ((hi & 0x0f) << 8));
    if (restorePsw) {
        cy_ = hi & 0x80; ac_ = hi & 0x40; f0_ = hi & 0x20;
        bank_ = (hi & 0x10) ? 1 : 0;
    }
}

void I8035::add(std::uint8_t v, bool withCarry) {
    const int c = (withCarry && cy_) ? 1 : 0;
    const int sum = a_ + v + c;
    ac_ = ((a_ & 0x0f) + (v & 0x0f) + c) > 0x0f;
    cy_ = sum > 0xff;
    a_ = static_cast<std::uint8_t>(sum);
}

void I8035::jumpPage(bool cond) {
    const std::uint16_t operandAt = pc_;
    const std::uint8_t dest = fetch();
    if (cond) pc_ = static_cast<std::uint16_t>((operandAt & 0xf00) | dest);
}

void I8035::tick(int cycles) {
    used_ += cycles;
    cycles_ += static_cast<std::uint64_t>(cycles);
    if (timerOn_) {
        prescale_ += cycles;
        while (prescale_ >= 32) {
            prescale_ -= 32;
            if (++timer_ == 0) overflow();
        }
    }
}

void I8035::takeInterrupt(std::uint16_t vector) {
    push();
    pc_ = vector;       // A11 is forced low
    inIrq_ = true;
    tick(2);
}

int I8035::step() {
    used_ = 0;
    // Counter mode: T1 falling edge.
    if (counterOn_ && io.t1) {
        const bool t1 = io.t1();
        if (t1Prev_ && !t1 && ++timer_ == 0) overflow();
        t1Prev_ = t1;
    } else if (io.t1) {
        t1Prev_ = io.t1();
    }
    if (!inIrq_) {
        if (irqEn_ && irq_) { takeInterrupt(3); return used_; }
        if (tcntiEn_ && timerIrqPending_) { timerIrqPending_ = false; takeInterrupt(7); return used_; }
    }

    const std::uint8_t op = fetch();
    tick(1);
    const int rr = op & 7;
    switch (op) {
    case 0x00: break;                                           // NOP
    case 0x02: if (io.busWrite) io.busWrite(a_); bus_ = a_; tick(1); break;  // OUTL BUS,A
    case 0x03: add(fetch(), false); tick(1); break;             // ADD A,#
    case 0x04: case 0x24: case 0x44: case 0x64: case 0x84: case 0xa4: case 0xc4: case 0xe4: {  // JMP
        const std::uint8_t lo = fetch();
        pc_ = static_cast<std::uint16_t>(((op & 0xe0) << 3) | lo | ((inIrq_ ? 0 : mb_) << 11));  // A11 is held low in an interrupt routine
        tick(1);
        break;
    }
    case 0x05: irqEn_ = true; break;                            // EN I
    case 0x07: --a_; break;                                     // DEC A
    case 0x08: a_ = io.busRead ? io.busRead() : (io.movxRead ? io.movxRead(0) : 0xff); tick(1); break;  // INS A,BUS
    case 0x09: a_ = static_cast<std::uint8_t>(p1_ & (io.p1Read ? io.p1Read() : 0xff)); tick(1); break;  // IN A,P1
    case 0x0a: a_ = static_cast<std::uint8_t>(p2_ & (io.p2Read ? io.p2Read() : 0xff)); tick(1); break;  // IN A,P2
    case 0x0c: case 0x0d: case 0x0e: case 0x0f: a_ = exp_[rr - 4 + 0] & 0x0f; tick(1); break;  // MOVD A,Pn
    case 0x10: case 0x11: ++ind(op & 1); break;                 // INC @Rr
    case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xb2: case 0xd2: case 0xf2:  // JBb
        jumpPage((a_ >> (op >> 5)) & 1); tick(1); break;
    case 0x13: add(fetch(), true); tick(1); break;              // ADDC A,#
    case 0x14: case 0x34: case 0x54: case 0x74: case 0x94: case 0xb4: case 0xd4: case 0xf4: {  // CALL
        const std::uint8_t lo = fetch();
        push();
        pc_ = static_cast<std::uint16_t>(((op & 0xe0) << 3) | lo | ((inIrq_ ? 0 : mb_) << 11));  // A11 is held low in an interrupt routine
        tick(1);
        break;
    }
    case 0x15: irqEn_ = false; break;                           // DIS I
    case 0x16: { const bool t = tf_; tf_ = false; jumpPage(t); tick(1); break; }  // JTF
    case 0x17: ++a_; break;                                     // INC A
    case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: ++r(rr); break;  // INC Rr
    case 0x20: case 0x21: { std::uint8_t& m = ind(op & 1); const std::uint8_t t = a_; a_ = m; m = t; break; }  // XCH A,@Rr
    case 0x23: a_ = fetch(); tick(1); break;                    // MOV A,#
    case 0x25: tcntiEn_ = true; break;                          // EN TCNTI
    case 0x26: jumpPage(io.t0 ? !io.t0() : true); tick(1); break;  // JNT0
    case 0x27: a_ = 0; break;                                   // CLR A
    case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: {  // XCH A,Rr
        std::uint8_t& m = r(rr); const std::uint8_t t = a_; a_ = m; m = t; break; }
    case 0x30: case 0x31: {                                     // XCHD A,@Rr
        std::uint8_t& m = ind(op & 1);
        const std::uint8_t t = a_;
        a_ = static_cast<std::uint8_t>((a_ & 0xf0) | (m & 0x0f));
        m = static_cast<std::uint8_t>((m & 0xf0) | (t & 0x0f));
        break;
    }
    case 0x35: tcntiEn_ = false; timerIrqPending_ = false; break;  // DIS TCNTI
    case 0x36: jumpPage(io.t0 ? io.t0() : false); tick(1); break;  // JT0
    case 0x37: a_ = static_cast<std::uint8_t>(~a_); break;      // CPL A
    case 0x39: writeP1(a_); tick(1); break;                     // OUTL P1,A
    case 0x3a: writeP2(a_); tick(1); break;                     // OUTL P2,A
    case 0x3c: case 0x3d: case 0x3e: case 0x3f: exp_[rr - 4] = a_ & 0x0f; tick(1); break;  // MOVD Pn,A
    case 0x40: case 0x41: a_ |= ind(op & 1); break;             // ORL A,@Rr
    case 0x42: a_ = timer_; break;                              // MOV A,T
    case 0x43: a_ |= fetch(); tick(1); break;                   // ORL A,#
    case 0x45: counterOn_ = true; timerOn_ = false; break;      // STRT CNT
    case 0x46: jumpPage(io.t1 ? !io.t1() : true); tick(1); break;  // JNT1
    case 0x47: a_ = static_cast<std::uint8_t>((a_ << 4) | (a_ >> 4)); break;  // SWAP A
    case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f: a_ |= r(rr); break;  // ORL A,Rr
    case 0x50: case 0x51: a_ &= ind(op & 1); break;             // ANL A,@Rr
    case 0x53: a_ &= fetch(); tick(1); break;                   // ANL A,#
    case 0x55: timerOn_ = true; counterOn_ = false; prescale_ = 0; break;  // STRT T
    case 0x56: jumpPage(io.t1 ? io.t1() : false); tick(1); break;  // JT1
    case 0x57: {                                                // DA A
        int a = a_;
        bool c = cy_;
        if ((a & 0x0f) > 9 || ac_) { a += 6; if (a > 0xff) c = true; }
        if ((a & 0xff) > 0x9f || c) { a += 0x60; c = true; }
        a_ = static_cast<std::uint8_t>(a);
        cy_ = c;
        break;
    }
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f: a_ &= r(rr); break;  // ANL A,Rr
    case 0x60: case 0x61: add(ind(op & 1), false); break;       // ADD A,@Rr
    case 0x62: timer_ = a_; break;                              // MOV T,A
    case 0x65: timerOn_ = counterOn_ = false; break;            // STOP TCNT
    case 0x67: { const bool c = a_ & 1; a_ = static_cast<std::uint8_t>((a_ >> 1) | (cy_ ? 0x80 : 0)); cy_ = c; break; }  // RRC A
    case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x6f: add(r(rr), false); break;  // ADD A,Rr
    case 0x70: case 0x71: add(ind(op & 1), true); break;        // ADDC A,@Rr
    case 0x75: break;                                           // ENT0 CLK
    case 0x76: jumpPage(f1_); tick(1); break;                   // JF1
    case 0x77: a_ = static_cast<std::uint8_t>((a_ >> 1) | (a_ << 7)); break;  // RR A
    case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: add(r(rr), true); break;  // ADDC A,Rr
    case 0x80: case 0x81: a_ = io.movxRead ? io.movxRead(r(op & 1)) : 0xff; tick(1); break;  // MOVX A,@Rr: address is the value in Rr
    case 0x83: pop(false); tick(1); break;                      // RET
    case 0x85: f0_ = false; break;                              // CLR F0
    case 0x86: jumpPage(irq_); tick(1); break;                  // JNI
    case 0x88: bus_ |= fetch(); if (io.busWrite) io.busWrite(bus_); tick(1); break;  // ORL BUS,#
    case 0x89: writeP1(static_cast<std::uint8_t>(p1_ | fetch())); tick(1); break;     // ORL P1,#
    case 0x8a: writeP2(static_cast<std::uint8_t>(p2_ | fetch())); tick(1); break;     // ORL P2,#
    case 0x8c: case 0x8d: case 0x8e: case 0x8f: exp_[rr - 4] |= a_ & 0x0f; tick(1); break;  // ORLD Pn,A
    case 0x90: case 0x91: if (io.movxWrite) io.movxWrite(r(op & 1), a_); tick(1); break;  // MOVX @Rr,A: address is the value in Rr
    case 0x93: pop(true); inIrq_ = false; tick(1); break;       // RETR
    case 0x95: f0_ = !f0_; break;                               // CPL F0
    case 0x96: jumpPage(a_ != 0); tick(1); break;               // JNZ
    case 0x97: cy_ = false; break;                              // CLR C
    case 0x98: bus_ &= fetch(); if (io.busWrite) io.busWrite(bus_); tick(1); break;  // ANL BUS,#
    case 0x99: writeP1(static_cast<std::uint8_t>(p1_ & fetch())); tick(1); break;     // ANL P1,#
    case 0x9a: writeP2(static_cast<std::uint8_t>(p2_ & fetch())); tick(1); break;     // ANL P2,#
    case 0x9c: case 0x9d: case 0x9e: case 0x9f: exp_[rr - 4] &= a_ & 0x0f; tick(1); break;  // ANLD Pn,A
    case 0xa0: case 0xa1: ind(op & 1) = a_; break;              // MOV @Rr,A
    case 0xa3: a_ = rd(static_cast<std::uint16_t>((pc_ & 0xf00) | a_)); tick(1); break;  // MOVP A,@A
    case 0xa5: f1_ = false; break;                              // CLR F1
    case 0xa7: cy_ = !cy_; break;                               // CPL C
    case 0xa8: case 0xa9: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf: r(rr) = a_; break;  // MOV Rr,A
    case 0xb0: case 0xb1: ind(op & 1) = fetch(); tick(1); break;  // MOV @Rr,#
    case 0xb3: pc_ = static_cast<std::uint16_t>((pc_ & 0xf00) | rd(static_cast<std::uint16_t>((pc_ & 0xf00) | a_))); tick(1); break;  // JMPP @A
    case 0xb5: f1_ = !f1_; break;                               // CPL F1
    case 0xb6: jumpPage(f0_); tick(1); break;                   // JF0
    case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf: r(rr) = fetch(); tick(1); break;  // MOV Rr,#
    case 0xc5: bank_ = 0; break;                                // SEL RB0
    case 0xc6: jumpPage(a_ == 0); tick(1); break;               // JZ
    case 0xc7: a_ = psw(); break;                               // MOV A,PSW
    case 0xc8: case 0xc9: case 0xca: case 0xcb: case 0xcc: case 0xcd: case 0xce: case 0xcf: --r(rr); break;  // DEC Rr
    case 0xd0: case 0xd1: a_ ^= ind(op & 1); break;             // XRL A,@Rr
    case 0xd3: a_ ^= fetch(); tick(1); break;                   // XRL A,#
    case 0xd5: bank_ = 1; break;                                // SEL RB1
    case 0xd7: setPsw(a_); break;                               // MOV PSW,A
    case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf: a_ ^= r(rr); break;  // XRL A,Rr
    case 0xe3: a_ = rd(static_cast<std::uint16_t>(0x300 | a_)); tick(1); break;  // MOVP3 A,@A
    case 0xe5: mb_ = 0; break;                                  // SEL MB0
    case 0xe6: jumpPage(!cy_); tick(1); break;                  // JNC
    case 0xe7: a_ = static_cast<std::uint8_t>((a_ << 1) | (a_ >> 7)); break;  // RL A
    case 0xe8: case 0xe9: case 0xea: case 0xeb: case 0xec: case 0xed: case 0xee: case 0xef:  // DJNZ Rr,addr
        --r(rr); jumpPage(r(rr) != 0); tick(1); break;
    case 0xf0: case 0xf1: a_ = ind(op & 1); break;              // MOV A,@Rr
    case 0xf5: mb_ = 1; break;                                  // SEL MB1
    case 0xf6: jumpPage(cy_); tick(1); break;                   // JC
    case 0xf7: { const bool c = a_ & 0x80; a_ = static_cast<std::uint8_t>((a_ << 1) | (cy_ ? 1 : 0)); cy_ = c; break; }  // RLC A
    case 0xf8: case 0xf9: case 0xfa: case 0xfb: case 0xfc: case 0xfd: case 0xfe: case 0xff: a_ = r(rr); break;  // MOV A,Rr
    default: break;  // unused opcodes act as NOP
    }
    return used_;
}

}  // namespace zen1::mcs48
