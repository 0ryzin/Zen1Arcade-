// SPDX-License-Identifier: GPL-3.0-or-later
//
// Capcom "Kabuki": a Z80 with the decryption inside the chip. Instructions and data are
// scrambled differently, and by address. Ported from MAME's kabuki.cpp (BSD-3-Clause,
// copyright-holders: Nicola Salmoria); keys are MAME's.
#pragma once

#include <cstdint>
#include <vector>

namespace zen1::cps1 {

struct KabukiKey {
    std::uint32_t swap1 = 0, swap2 = 0;
    std::uint16_t addr = 0;
    std::uint8_t xorKey = 0;
    bool set() const { return swap1 || swap2; }
};

std::uint8_t kabukiDecodeByte(std::uint8_t src, const KabukiKey& k, int select);
inline int kabukiOpcodeSelect(int address, const KabukiKey& k) { return address + k.addr; }
inline int kabukiDataSelect(int address, const KabukiKey& k) { return (address ^ 0x1fc0) + k.addr + 1; }

// Decrypts the first 32 KB (the banks above hold plain music data): `rom` becomes the data
// view, `opcodes` the instruction view.
void kabukiDecodeCps1(std::vector<std::uint8_t>& rom, std::vector<std::uint8_t>& opcodes, const KabukiKey& k);

}  // namespace zen1::cps1
