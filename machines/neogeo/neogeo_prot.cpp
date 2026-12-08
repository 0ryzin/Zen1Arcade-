// SPDX-License-Identifier: GPL-3.0-or-later
#include "neogeo_prot.hpp"

#include <array>
#include <stdexcept>

namespace zen1::neogeo {
namespace {

#include "neogeo_cmc42_tables.inc"

// MAME's bitswap<N>(v, bN-1, ..., b0): output bit N-1-k takes input bit args[k].
template <size_t N>
std::uint32_t bitswap(std::uint32_t v, const std::array<int, N>& bits) {
    std::uint32_t r = 0;
    for (size_t k = 0; k < N; ++k) r |= ((v >> bits[k]) & 1u) << (N - 1 - k);
    return r;
}

constexpr std::uint8_t kMslug3GfxKey = 0xad;

std::uint16_t getWord(const std::vector<std::uint8_t>& p, size_t w) {
    return static_cast<std::uint16_t>(p[w * 2] << 8 | p[w * 2 + 1]);
}
void setWord(std::vector<std::uint8_t>& p, size_t w, std::uint16_t v) {
    p[w * 2] = static_cast<std::uint8_t>(v >> 8);
    p[w * 2 + 1] = static_cast<std::uint8_t>(v);
}

void cmcDecryptPair(std::uint8_t* r0, std::uint8_t* r1, std::uint8_t c0, std::uint8_t c1, const std::uint8_t* table0hi,
                    const std::uint8_t* table0lo, const std::uint8_t* table1, std::uint32_t base, bool invert) {
    const std::uint8_t tmp = table1[(base & 0xff) ^ kAddress07Xor[(base >> 8) & 0xff]];
    const std::uint8_t xor0 = static_cast<std::uint8_t>((table0hi[(base >> 8) & 0xff] & 0xfe) | (tmp & 0x01));
    const std::uint8_t xor1 = static_cast<std::uint8_t>((tmp & 0xfe) | (table0lo[(base >> 8) & 0xff] & 0x01));
    if (invert) { *r0 = c1 ^ xor0; *r1 = c0 ^ xor1; }
    else { *r0 = c0 ^ xor0; *r1 = c1 ^ xor1; }
}

}  // namespace

void smaMslug3Decrypt68k(std::vector<std::uint8_t>& prog) {
    if (prog.size() < 0x900000) throw std::runtime_error("SMA: program region too small");
    // Swap data lines on the whole ROMs.
    constexpr std::array<int, 16> dataBits{4, 11, 14, 3, 1, 13, 0, 7, 2, 8, 12, 15, 10, 9, 5, 6};
    for (size_t i = 0; i < 0x800000 / 2; ++i)
        setWord(prog, 0x100000 / 2 + i, static_cast<std::uint16_t>(bitswap(getWord(prog, 0x100000 / 2 + i), dataBits)));
    // Swap address lines and relocate the fixed part (0x000000-0x0bffff).
    constexpr std::array<int, 19> fixBits{18, 15, 2, 1, 13, 3, 0, 9, 6, 16, 4, 11, 5, 7, 12, 17, 14, 10, 8};
    for (size_t i = 0; i < 0x0c0000 / 2; ++i)
        setWord(prog, i, getWord(prog, 0x5d0000 / 2 + bitswap(static_cast<std::uint32_t>(i), fixBits)));
    // Swap address lines inside each 64 KB block of the banked part.
    constexpr std::array<int, 15> bankBits{2, 11, 0, 14, 6, 4, 13, 8, 9, 3, 10, 7, 5, 12, 1};
    std::vector<std::uint16_t> buffer(0x10000 / 2);
    for (size_t i = 0; i < 0x800000 / 2; i += 0x10000 / 2) {
        for (size_t j = 0; j < buffer.size(); ++j) buffer[j] = getWord(prog, 0x100000 / 2 + i + j);
        for (size_t j = 0; j < buffer.size(); ++j)
            setWord(prog, 0x100000 / 2 + i + j, buffer[bitswap(static_cast<std::uint32_t>(j), bankBits)]);
    }
}

void cmc42GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor) {
    const std::uint32_t size = static_cast<std::uint32_t>(rom.size());
    std::vector<std::uint8_t> buf(rom.size());
    // Data XOR.
    for (std::uint32_t rpos = 0; rpos < size / 4; ++rpos) {
        cmcDecryptPair(&buf[4 * rpos + 0], &buf[4 * rpos + 3], rom[4 * rpos + 0], rom[4 * rpos + 3], kType0T03, kType0T12,
                       kType1T03, rpos, (rpos >> 8) & 1);
        cmcDecryptPair(&buf[4 * rpos + 1], &buf[4 * rpos + 2], rom[4 * rpos + 1], rom[4 * rpos + 2], kType0T12, kType0T03,
                       kType1T12, rpos, ((rpos >> 16) ^ kAddress1623Xor2[(rpos >> 8) & 0xff]) & 1);
    }
    // Address XOR.
    for (std::uint32_t rpos = 0; rpos < size / 4; ++rpos) {
        std::uint32_t baser = rpos ^ static_cast<std::uint32_t>(extraXor);
        baser ^= static_cast<std::uint32_t>(kAddress815Xor1[(baser >> 16) & 0xff]) << 8;
        baser ^= static_cast<std::uint32_t>(kAddress815Xor2[baser & 0xff]) << 8;
        baser ^= static_cast<std::uint32_t>(kAddress1623Xor1[baser & 0xff]) << 16;
        baser ^= static_cast<std::uint32_t>(kAddress1623Xor2[(baser >> 8) & 0xff]) << 16;
        baser ^= kAddress07Xor[(baser >> 8) & 0xff];
        baser &= (size / 4) - 1;  // clamp to the real ROM size (power of two for the supported sets)
        for (int k = 0; k < 4; ++k) rom[4 * rpos + k] = buf[4 * baser + k];
    }
}

void cmcSfixExtract(const std::vector<std::uint8_t>& sprites, std::vector<std::uint8_t>& fixed) {
    const size_t n = fixed.size();
    const std::uint8_t* src = sprites.data() + sprites.size() - n;
    for (size_t i = 0; i < n; ++i)
        fixed[i] = src[(i & ~size_t{0x1f}) + ((i & 7) << 2) + ((~i & 8) >> 2) + ((i & 0x10) >> 4)];
}

Protection Protection::forId(const std::string& id) {
    Protection p;
    p.id = id;
    if (id == "sma_mslug3") {
        p.bankSelect = 0x2fffe4;
        p.protRead = 0x2fe446;
        p.fixBank = FixBankType::Garou;
    } else if (!id.empty()) {
        throw std::runtime_error("unknown Neo Geo protection " + id);
    }
    return p;
}

void Protection::decrypt(std::vector<std::uint8_t>& prog, std::vector<std::uint8_t>& sprites,
                         std::vector<std::uint8_t>& fixed) const {
    if (id == "sma_mslug3") {
        smaMslug3Decrypt68k(prog);
        cmc42GfxDecrypt(sprites, kMslug3GfxKey);
        cmcSfixExtract(sprites, fixed);
    }
}

std::uint32_t Protection::bankBase(std::uint16_t value) const {
    static const std::uint32_t kMslug3Banks[64] = {
        0x000000, 0x020000, 0x040000, 0x060000, 0x070000, 0x090000, 0x0b0000, 0x0d0000,
        0x0e0000, 0x0f0000, 0x120000, 0x130000, 0x140000, 0x150000, 0x180000, 0x190000,
        0x1a0000, 0x1b0000, 0x1e0000, 0x1f0000, 0x200000, 0x210000, 0x240000, 0x250000,
        0x260000, 0x270000, 0x2a0000, 0x2b0000, 0x2c0000, 0x2d0000, 0x300000, 0x310000,
        0x320000, 0x330000, 0x360000, 0x370000, 0x380000, 0x390000, 0x3c0000, 0x3d0000,
        0x400000, 0x410000, 0x440000, 0x450000, 0x460000, 0x470000, 0x4a0000, 0x4b0000,
        0x4c0000,  // the rest is unused (zero, as in MAME)
    };
    constexpr std::array<int, 6> selBits{9, 3, 6, 15, 12, 14};
    const std::uint32_t sel = bitswap(value, selBits);
    return 0x100000 + kMslug3Banks[sel];
}

}  // namespace zen1::neogeo
