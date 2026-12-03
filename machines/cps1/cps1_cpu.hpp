// SPDX-License-Identifier: GPL-3.0-or-later
// The CPS-1 / CPS-2 68000 bus adapter (private to the module).
#pragma once

#include "cps1.hpp"

#include <Moira.h>

namespace zen1::cps1 {

// ---------------------------------------------------------------- 68000 ---

struct Cps1Machine::Cpu68k : moira::Moira {
    Cps1Machine* m = nullptr;
    // CPS-2: every program-space read (instruction words, immediates and PC-relative data, in
    // words and in bytes) goes through the decrypting 68000 and comes from the decrypted copy of
    // the ROM; data-space reads see the ROM as it is. A byte read takes the byte of the
    // decrypted word. Games keep lookup tables in the encrypted code area and read them with
    // PC-relative byte accesses (e.g. the Super Street Fighter II character-select cursor map).
    bool decryptedRead(moira::u32 a) const {
        return !m->decryptedOpcodes().empty() && a < 0x400000 && (getFC() & 3) == 2;
    }
    moira::u8 read8(moira::u32 a) const override {
        a &= 0xffffff;
        if (decryptedRead(a)) {
            const std::uint16_t w = m->decryptedOpcodes()[a >> 1];
            return static_cast<moira::u8>((a & 1) ? w : (w >> 8));
        }
        return m->read8(a);
    }
    moira::u16 read16(moira::u32 a) const override {
        a &= 0xffffff;
        if (decryptedRead(a)) return m->decryptedOpcodes()[a >> 1];
        return m->read16(a);
    }
    void write8(moira::u32 a, moira::u8 v) const override { m->write8(a & 0xffffff, v); }
    void write16(moira::u32 a, moira::u16 v) const override { m->write16(a & 0xffffff, v); }
    // The 68000 has a 16-bit bus: long accesses are two word accesses.
    moira::u32 read32(moira::u32 a) const override {
        return (static_cast<moira::u32>(read16(a)) << 16) | read16(a + 2);
    }
    void write32(moira::u32 a, moira::u32 v) const override {
        write16(a, static_cast<moira::u16>(v >> 16));
        write16(a + 2, static_cast<moira::u16>(v));
    }
    // Interrupt acknowledge cycle: CPS1 clears its IRQ lines here and the
    // 68000 uses the autovector.
    moira::IrqMode readIrqVector(moira::u8, moira::u8*) const override {
        m->acknowledgeIrq();
        const_cast<Cpu68k*>(this)->setIPL(0);
        return moira::IrqMode::AUTO;
    }
};

}  // namespace zen1::cps1
