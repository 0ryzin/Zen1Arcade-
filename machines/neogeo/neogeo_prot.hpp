// SPDX-License-Identifier: GPL-3.0-or-later
//
// Neo Geo cartridge protection:
//  - SMA: encrypted 68000 program, scrambled bank switching, protection read.
//  - CMC42 / CMC50: encrypted sprite graphics, the fix layer stored at the
//    end of the sprite ROMs; CMC50 also encrypts the Z80 (M1) program.
//  - NEO-PCM2: encrypted (address-scrambled) ADPCM sample ROMs.
//  - NEO-PVC: encrypted 68000 program, 8 KB of cartridge RAM at 0x2fe000
//    with a palette pack/unpack helper, bank switching through that RAM.
//  - Bootleg fix-layer bit order (the Metal Slug 6 bootleg of Metal Slug 3).
//
// Algorithms and tables follow MAME's devices/bus/neogeo (prot_sma.cpp,
// prot_cmc.cpp, prot_pcm2.cpp, prot_pvc.cpp, prot_misc.cpp, sma.cpp, pvc.cpp;
// BSD-3-Clause, copyright-holders: S. Smith, David Haywood, Fabio Priuli,
// with decode and banking information credited there to Razoola, Mr K,
// Elsemi, IQ_132, fataku and others). Only the variants tested with a real
// ROM set are wired to games (see tools/gen_neogeo_games.py, PROTECTED).
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace zen1::neogeo {

enum class FixBankType { Standard, Garou };

struct Protection {
    std::string id;                    // "" (none), "sma_mslug3", "pcm2_mslug4", "pvc_mslug5", "boot_mslug3b6"
    bool sma() const { return id.rfind("sma_", 0) == 0; }
    bool pvc() const { return id.rfind("pvc_", 0) == 0; }
    // SMA register addresses (68000 byte addresses of the 16-bit register).
    std::uint32_t bankSelect = 0;      // write: scrambled bank number
    std::uint32_t protRead = 0;        // read: fixed value 0x9a37
    FixBankType fixBank = FixBankType::Standard;

    static Protection forId(const std::string& id);

    // Decrypts the cartridge regions in place: "maincpu" (big-endian 68000
    // bytes), "sprites" (the raw C ROM interleave), "fixed" (filled from the
    // sprites for CMC games), "audiocrypt" -> "audiocpu" (CMC50 M1), "adpcma".
    void decrypt(std::map<std::string, std::vector<std::uint8_t>>& regions) const;
    // Address of the bank window's base in prog for a value written to bankSelect.
    std::uint32_t bankBase(std::uint16_t value) const;
};

// NEO-PVC cartridge RAM (0x2fe000-0x2fffff, 0x1000 words) and its helpers.
class PvcRam {
public:
    std::uint16_t read(std::uint32_t addr) const { return ram_[(addr >> 1) & 0xfff]; }
    // Returns true when the write selected a new bank (bankBase() then has it).
    bool write(std::uint32_t addr, std::uint16_t value, std::uint16_t mask = 0xffff);
    std::uint32_t bankBase();  // as MAME's get_bank_base(): reads and acknowledges the bank registers
    std::vector<std::uint8_t> save() const;
    void load(const std::vector<std::uint8_t>& d);
    void reset() { ram_.fill(0); }

private:
    std::array<std::uint16_t, 0x1000> ram_{};
};

// Exposed for tests.
void smaMslug3Decrypt68k(std::vector<std::uint8_t>& prog);
void cmc42GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor);
void cmc50GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor);
void cmcSfixExtract(const std::vector<std::uint8_t>& sprites, std::vector<std::uint8_t>& fixed);
// CMC50 M1: decrypts the 512 KB crypt region and builds the Z80 region (0x90000: M1 at 0 and at 0x10000).
void cmc50M1Decrypt(const std::vector<std::uint8_t>& crypt, std::vector<std::uint8_t>& audiocpu);
std::uint16_t cmc50M1Key(const std::vector<std::uint8_t>& crypt);
void pcm2Decrypt(std::vector<std::uint8_t>& ym, int value);
void pcm2Swap(std::vector<std::uint8_t>& ym, int value);
void pvcMslug5Decrypt68k(std::vector<std::uint8_t>& prog);
void bootSfixDecrypt(std::vector<std::uint8_t>& fixed, int value);

}  // namespace zen1::neogeo
