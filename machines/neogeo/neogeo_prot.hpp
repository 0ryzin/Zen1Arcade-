// SPDX-License-Identifier: GPL-3.0-or-later
//
// Neo Geo cartridge protection: the SMA chip (encrypted 68000 program,
// scrambled bank switching, protection read) and the CMC42 chip (encrypted
// sprite graphics, fix layer stored at the end of the sprite ROMs).
//
// Algorithms and tables follow MAME's devices/bus/neogeo (prot_sma.cpp,
// prot_cmc.cpp, sma.cpp; BSD-3-Clause, copyright-holders: S. Smith,
// David Haywood, Fabio Priuli, with decode and banking information credited
// there to Razoola and Mr K). Only the variants tested with a real ROM set
// are wired to games (see tools/gen_neogeo_games.py, PROTECTED).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace zen1::neogeo {

enum class FixBankType { Standard, Garou };

struct Protection {
    std::string id;                    // "" (none) or e.g. "sma_mslug3"
    bool sma() const { return id.rfind("sma_", 0) == 0; }
    // SMA register addresses (68000 byte addresses of the 16-bit register).
    std::uint32_t bankSelect = 0;      // write: scrambled bank number
    std::uint32_t protRead = 0;        // read: fixed value 0x9a37
    FixBankType fixBank = FixBankType::Standard;

    static Protection forId(const std::string& id);

    // Decrypts the regions in place. prog: big-endian 68000 bytes, 0x900000
    // long; sprites: the raw C ROM interleave; fixed: filled from the sprites.
    void decrypt(std::vector<std::uint8_t>& prog, std::vector<std::uint8_t>& sprites,
                 std::vector<std::uint8_t>& fixed) const;
    // Address of the bank window's base in prog for a value written to bankSelect.
    std::uint32_t bankBase(std::uint16_t value) const;
};

// Exposed for tests.
void smaMslug3Decrypt68k(std::vector<std::uint8_t>& prog);
void cmc42GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor);
void cmcSfixExtract(const std::vector<std::uint8_t>& sprites, std::vector<std::uint8_t>& fixed);

}  // namespace zen1::neogeo
