// SPDX-License-Identifier: GPL-3.0-or-later
#include "neogeo_prot.hpp"

#include <array>
#include <algorithm>
#include <stdexcept>

namespace zen1::neogeo {
namespace {

#include "neogeo_cmc42_tables.inc"
#include "neogeo_cmc50_tables.inc"

struct CmcTables {
    const std::uint8_t *t0_03, *t0_12, *t1_03, *t1_12, *a815x1, *a815x2, *a1623x1, *a1623x2, *a07;
};
const CmcTables kCmc42{kType0T03, kType0T12, kType1T03, kType1T12, kAddress815Xor1, kAddress815Xor2,
                       kAddress1623Xor1, kAddress1623Xor2, kAddress07Xor};
const CmcTables kCmc50{kC50Type0T03, kC50Type0T12, kC50Type1T03, kC50Type1T12, kC50Address815Xor1,
                       kC50Address815Xor2, kC50Address1623Xor1, kC50Address1623Xor2, kC50Address07Xor};

// MAME's bitswap<N>(v, bN-1, ..., b0): output bit N-1-k takes input bit args[k].
template <size_t N>
std::uint32_t bitswap(std::uint32_t v, const std::array<int, N>& bits) {
    std::uint32_t r = 0;
    for (size_t k = 0; k < N; ++k) r |= ((v >> bits[k]) & 1u) << (N - 1 - k);
    return r;
}

constexpr std::uint8_t kMslug3GfxKey = 0xad;
constexpr std::uint8_t kMslug4GfxKey = 0x31;
constexpr std::uint8_t kMslug5GfxKey = 0x19;

std::uint16_t getWord(const std::vector<std::uint8_t>& p, size_t w) {
    return static_cast<std::uint16_t>(p[w * 2] << 8 | p[w * 2 + 1]);
}
void setWord(std::vector<std::uint8_t>& p, size_t w, std::uint16_t v) {
    p[w * 2] = static_cast<std::uint8_t>(v >> 8);
    p[w * 2 + 1] = static_cast<std::uint8_t>(v);
}

void cmcDecryptPair(std::uint8_t* r0, std::uint8_t* r1, std::uint8_t c0, std::uint8_t c1, const std::uint8_t* table0hi,
                    const std::uint8_t* table0lo, const std::uint8_t* table1, const std::uint8_t* a07, std::uint32_t base,
                    bool invert) {
    const std::uint8_t tmp = table1[(base & 0xff) ^ a07[(base >> 8) & 0xff]];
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

namespace {

void cmcGfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor, const CmcTables& t) {
    const std::uint32_t size = static_cast<std::uint32_t>(rom.size());
    std::vector<std::uint8_t> buf(rom.size());
    // Data XOR.
    for (std::uint32_t rpos = 0; rpos < size / 4; ++rpos) {
        cmcDecryptPair(&buf[4 * rpos + 0], &buf[4 * rpos + 3], rom[4 * rpos + 0], rom[4 * rpos + 3], t.t0_03, t.t0_12,
                       t.t1_03, t.a07, rpos, (rpos >> 8) & 1);
        cmcDecryptPair(&buf[4 * rpos + 1], &buf[4 * rpos + 2], rom[4 * rpos + 1], rom[4 * rpos + 2], t.t0_12, t.t0_03,
                       t.t1_12, t.a07, rpos, ((rpos >> 16) ^ t.a1623x2[(rpos >> 8) & 0xff]) & 1);
    }
    // Address XOR.
    for (std::uint32_t rpos = 0; rpos < size / 4; ++rpos) {
        std::uint32_t baser = rpos ^ static_cast<std::uint32_t>(extraXor);
        baser ^= static_cast<std::uint32_t>(t.a815x1[(baser >> 16) & 0xff]) << 8;
        baser ^= static_cast<std::uint32_t>(t.a815x2[baser & 0xff]) << 8;
        baser ^= static_cast<std::uint32_t>(t.a1623x1[baser & 0xff]) << 16;
        baser ^= static_cast<std::uint32_t>(t.a1623x2[(baser >> 8) & 0xff]) << 16;
        baser ^= t.a07[(baser >> 8) & 0xff];
        if (size == 0x3000000) {  // 32 MB + 16 MB of ROM (MAME: preisle2; also Metal Slug 4)
            if (rpos < 0x2000000 / 4) baser &= (0x2000000 / 4) - 1;
            else baser = 0x2000000 / 4 + (baser & ((0x1000000 / 4) - 1));
        } else if (size == 0x6000000) {
            if (rpos < 0x4000000 / 4) baser &= (0x4000000 / 4) - 1;
            else baser = 0x4000000 / 4 + (baser & ((0x1000000 / 4) - 1));
        } else {
            baser &= (size / 4) - 1;  // clamp to the real ROM size
        }
        for (int k = 0; k < 4; ++k) rom[4 * rpos + k] = buf[4 * baser + k];
    }
}

}  // namespace

void cmc42GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor) { cmcGfxDecrypt(rom, extraXor, kCmc42); }
void cmc50GfxDecrypt(std::vector<std::uint8_t>& rom, int extraXor) { cmcGfxDecrypt(rom, extraXor, kCmc50); }

std::uint16_t cmc50M1Key(const std::vector<std::uint8_t>& crypt) {
    // The CMC50 checksums the first 64 KB of the M1 ROM; the key is that sum.
    std::uint16_t key = 0;
    for (size_t i = 0; i < 0x10000 && i < crypt.size(); ++i) key = static_cast<std::uint16_t>(key + crypt[i]);
    return key;
}

void cmc50M1Decrypt(const std::vector<std::uint8_t>& cryptIn, std::vector<std::uint8_t>& audiocpu) {
    static const int kP1[8][16] = {
        {15, 14, 10, 7, 1, 2, 3, 8, 0, 12, 11, 13, 6, 9, 5, 4}, {7, 1, 8, 11, 15, 9, 2, 3, 5, 13, 4, 14, 10, 0, 6, 12},
        {8, 6, 14, 3, 10, 7, 15, 1, 4, 0, 2, 5, 13, 11, 12, 9}, {2, 8, 15, 9, 3, 4, 11, 7, 13, 6, 0, 10, 1, 12, 14, 5},
        {1, 13, 6, 15, 14, 3, 8, 10, 9, 4, 7, 12, 5, 2, 0, 11}, {11, 15, 3, 4, 7, 0, 9, 2, 6, 14, 12, 1, 8, 5, 10, 13},
        {10, 5, 13, 8, 6, 15, 1, 14, 11, 9, 3, 0, 12, 7, 4, 2}, {9, 3, 7, 0, 2, 12, 4, 11, 14, 10, 5, 8, 15, 13, 1, 6},
    };
    constexpr size_t kSize = 0x80000;
    std::vector<std::uint8_t> crypt = cryptIn;
    crypt.resize(kSize, 0);
    const std::uint16_t key = cmc50M1Key(crypt);
    constexpr std::array<int, 16> keyBits{12, 0, 2, 4, 8, 15, 7, 13, 10, 1, 3, 6, 11, 9, 14, 5};
    constexpr std::array<int, 16> outBits{7, 15, 14, 6, 5, 13, 12, 4, 11, 3, 10, 2, 9, 1, 8, 0};
    const std::uint32_t keyMix = bitswap(key, keyBits);
    std::array<std::array<int, 16>, 8> perm{};
    for (int b = 0; b < 8; ++b)
        for (int k = 0; k < 16; ++k) perm[static_cast<size_t>(b)][static_cast<size_t>(k)] = kP1[b][15 - k];
    std::vector<std::uint8_t> dec(kSize);
    for (std::uint32_t i = 0; i < kSize; ++i) {
        const std::uint32_t block = (i >> 16) & 7;
        std::uint32_t aux = (i & 0xffff) ^ keyMix;
        aux = bitswap(aux, perm[block]);
        aux ^= kM1Address07Xor[(aux >> 8) & 0xff];
        aux ^= static_cast<std::uint32_t>(kM1Address815Xor[aux & 0xff]) << 8;
        aux = bitswap(aux & 0xffff, outBits);
        dec[i] = crypt[(block << 16) | aux];
    }
    // The machine places this region's start at Z80 0x0000 and again at the bank base 0x10000.
    audiocpu.assign(0x90000, 0xff);
    std::copy(dec.begin(), dec.end(), audiocpu.begin());
}

void pcm2Decrypt(std::vector<std::uint8_t>& ym, int value) {
    // Swaps 16-bit words inside groups of `value` bytes (moves whole words: byte order does not matter).
    const size_t group = static_cast<size_t>(value);
    std::vector<std::uint8_t> buf(group);
    for (size_t i = 0; i + group <= ym.size(); i += group) {
        std::copy(ym.begin() + static_cast<std::ptrdiff_t>(i), ym.begin() + static_cast<std::ptrdiff_t>(i + group), buf.begin());
        for (size_t j = 0; j < group / 2; ++j) {
            const size_t from = (j ^ (group / 4)) * 2;
            ym[i + j * 2] = buf[from];
            ym[i + j * 2 + 1] = buf[from + 1];
        }
    }
}

void pcm2Swap(std::vector<std::uint8_t>& ym, int value) {
    static const std::uint32_t kAddrs[7][2] = {{0x000000, 0xa5000}, {0xffce20, 0x01000}, {0xfe2cf6, 0x4e001},
                                               {0xffac28, 0xc2000}, {0xfeb2c0, 0x0a000}, {0xff14ea, 0xa7001},
                                               {0xffb440, 0x02000}};
    static const std::uint8_t kXor[7][8] = {{0xf9, 0xe0, 0x5d, 0xf3, 0xea, 0x92, 0xbe, 0xef},
                                            {0xc4, 0x83, 0xa8, 0x5f, 0x21, 0x27, 0x64, 0xaf},
                                            {0xc3, 0xfd, 0x81, 0xac, 0x6d, 0xe7, 0xbf, 0x9e},
                                            {0xc3, 0xfd, 0x81, 0xac, 0x6d, 0xe7, 0xbf, 0x9e},
                                            {0xcb, 0x29, 0x7d, 0x43, 0xd2, 0x3a, 0xc2, 0xb4},
                                            {0x4b, 0xa4, 0x63, 0x46, 0xf0, 0x91, 0xea, 0x62},
                                            {0x4b, 0xa4, 0x63, 0x46, 0xf0, 0x91, 0xea, 0x62}};
    constexpr std::uint32_t kSize = 0x1000000;
    if (ym.size() < kSize) ym.resize(kSize, 0);
    const std::vector<std::uint8_t> buf(ym.begin(), ym.begin() + kSize);
    constexpr std::array<int, 24> bits{23, 22, 21, 20, 19, 18, 17, 0, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 16};
    for (std::uint32_t i = 0; i < kSize; ++i) {
        std::uint32_t j = bitswap(i, bits) ^ kAddrs[value][1];
        const std::uint32_t d = (i + kAddrs[value][0]) & 0xffffff;
        ym[j & 0xffffff] = buf[d] ^ kXor[value][j & 7];
    }
}

void pvcMslug5Decrypt68k(std::vector<std::uint8_t>& rom) {
    // MAME runs this on the region as loaded (big-endian byte order, the same as this buffer), so
    // its BYTE_XOR_LE(i) is i ^ 1 here: the XOR key is indexed by address ^ 1 and the scrambled
    // 16-bit value is made of bytes i (low) and i + 3 (high) of each 4-byte group.
    static const std::uint8_t kXor1[0x20] = {0xc2, 0x4b, 0x74, 0xfd, 0x0b, 0x34, 0xeb, 0xd7, 0x10, 0x6d, 0xf9,
                                             0xce, 0x5d, 0xd5, 0x61, 0x29, 0xf5, 0xbe, 0x0d, 0x82, 0x72, 0x45,
                                             0x0f, 0x24, 0xb3, 0x34, 0x1b, 0x99, 0xea, 0x09, 0xf3, 0x03};
    static const std::uint8_t kXor2[0x20] = {0x36, 0x09, 0xb0, 0x64, 0x95, 0x0f, 0x90, 0x42, 0x6e, 0x0f, 0x30,
                                             0xf6, 0xe5, 0x08, 0x30, 0x64, 0x08, 0x04, 0x00, 0x2f, 0x72, 0x09,
                                             0xa0, 0x13, 0xc9, 0x0b, 0xa0, 0x3e, 0xc2, 0x00, 0x40, 0x2b};
    constexpr size_t kSize = 0x800000;
    if (rom.size() < kSize) throw std::runtime_error("PVC: program region too small");
    for (size_t a = 0; a < 0x100000; ++a) rom[a] ^= kXor1[(a ^ 1) % 0x20];
    for (size_t a = 0x100000; a < kSize; ++a) rom[a] ^= kXor2[(a ^ 1) % 0x20];
    constexpr std::array<int, 16> wordBits{15, 14, 13, 12, 10, 11, 8, 9, 6, 7, 4, 5, 3, 2, 1, 0};
    for (size_t i = 0x100000; i < kSize; i += 4) {
        // MAME: rom16 = rom[BYTE_XOR_LE(i+1)] | rom[BYTE_XOR_LE(i+2)] << 8.
        std::uint32_t w = static_cast<std::uint32_t>(rom[i] | rom[i + 3] << 8);
        w = bitswap(w, wordBits);
        rom[i] = static_cast<std::uint8_t>(w);
        rom[i + 3] = static_cast<std::uint8_t>(w >> 8);
    }
    std::vector<std::uint8_t> buf(rom.begin(), rom.begin() + kSize);
    constexpr std::array<int, 8> blkBits{7, 6, 5, 4, 1, 0, 3, 2};
    for (size_t i = 0; i < 0x100000 / 0x10000; ++i) {
        const size_t ofst = (i & 0xf0) + bitswap(static_cast<std::uint32_t>(i & 0x0f), blkBits);
        std::copy_n(buf.begin() + static_cast<std::ptrdiff_t>(ofst * 0x10000), 0x10000, rom.begin() + static_cast<std::ptrdiff_t>(i * 0x10000));
    }
    constexpr std::array<int, 8> pageBits{5, 4, 7, 6, 1, 0, 3, 2};
    for (size_t i = 0x100000; i < kSize; i += 0x100) {
        const size_t ofst = (i & 0xf000ff) + ((i & 0x000f00) ^ 0x00700) +
                            (static_cast<size_t>(bitswap(static_cast<std::uint32_t>((i & 0x0ff000) >> 12), pageBits)) << 12);
        std::copy_n(buf.begin() + static_cast<std::ptrdiff_t>(ofst), 0x100, rom.begin() + static_cast<std::ptrdiff_t>(i));
    }
    buf.assign(rom.begin(), rom.begin() + kSize);
    std::copy_n(buf.begin() + 0x700000, 0x100000, rom.begin() + 0x100000);
    std::copy_n(buf.begin() + 0x100000, 0x600000, rom.begin() + 0x200000);
}

void bootSfixDecrypt(std::vector<std::uint8_t>& fixed, int value) {
    if (value == 1) {
        const std::vector<std::uint8_t> buf = fixed;
        for (size_t i = 0; i + 0x10 <= fixed.size(); i += 0x10) {
            std::copy_n(buf.begin() + static_cast<std::ptrdiff_t>(i + 8), 8, fixed.begin() + static_cast<std::ptrdiff_t>(i));
            std::copy_n(buf.begin() + static_cast<std::ptrdiff_t>(i), 8, fixed.begin() + static_cast<std::ptrdiff_t>(i + 8));
        }
    } else if (value == 2) {
        constexpr std::array<int, 8> bits{7, 6, 0, 4, 3, 2, 1, 5};
        for (auto& b : fixed) b = static_cast<std::uint8_t>(bitswap(b, bits));
    }
}

// ---- NEO-PVC cartridge RAM ----

bool PvcRam::write(std::uint32_t addr, std::uint16_t value, std::uint16_t mask) {
    const std::uint32_t off = (addr >> 1) & 0xfff;
    ram_[off] = static_cast<std::uint16_t>((ram_[off] & ~mask) | (value & mask));
    if (off == 0xff0) {  // unpack a packed palette colour
        const std::uint16_t pen = ram_[0xff0];
        const std::uint16_t b = static_cast<std::uint16_t>(((pen & 0x000f) << 1) | ((pen & 0x1000) >> 12));
        const std::uint16_t g = static_cast<std::uint16_t>(((pen & 0x00f0) >> 3) | ((pen & 0x2000) >> 13));
        const std::uint16_t r = static_cast<std::uint16_t>(((pen & 0x0f00) >> 7) | ((pen & 0x4000) >> 14));
        const std::uint16_t sh = static_cast<std::uint16_t>((pen & 0x8000) >> 15);
        ram_[0xff1] = static_cast<std::uint16_t>((g << 8) | b);
        ram_[0xff2] = static_cast<std::uint16_t>((sh << 8) | r);
    } else if (off == 0xff4 || off == 0xff5) {  // pack one
        const std::uint16_t gb = ram_[0xff4], sr = ram_[0xff5];
        ram_[0xff6] = static_cast<std::uint16_t>(((gb & 0x001e) >> 1) | ((gb & 0x1e00) >> 5) | ((sr & 0x001e) << 7) |
                                                 ((gb & 0x0001) << 12) | ((gb & 0x0100) << 5) | ((sr & 0x0001) << 14) |
                                                 ((sr & 0x0100) << 7));
    }
    return off >= 0xff8;
}

std::uint32_t PvcRam::bankBase() {
    const std::uint32_t bank = static_cast<std::uint32_t>((ram_[0xff8] >> 8) | (ram_[0xff9] << 8));
    ram_[0xff8] = static_cast<std::uint16_t>((ram_[0xff8] & 0xfe00) | 0x00a0);
    ram_[0xff9] &= 0x7fff;
    return bank + 0x100000;
}

std::vector<std::uint8_t> PvcRam::save() const {
    std::vector<std::uint8_t> d(ram_.size() * 2);
    for (size_t i = 0; i < ram_.size(); ++i) {
        d[i * 2] = static_cast<std::uint8_t>(ram_[i] >> 8);
        d[i * 2 + 1] = static_cast<std::uint8_t>(ram_[i]);
    }
    return d;
}

void PvcRam::load(const std::vector<std::uint8_t>& d) {
    for (size_t i = 0; i < ram_.size() && i * 2 + 1 < d.size(); ++i)
        ram_[i] = static_cast<std::uint16_t>(d[i * 2] << 8 | d[i * 2 + 1]);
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
    } else if (id == "pcm2_mslug4" || id == "pvc_mslug5") {
        p.fixBank = FixBankType::Garou;  // MAME's fixed bank type 1
    } else if (id == "boot_mslug3b6") {
        // standard bank switching, no fix banking
    } else if (!id.empty()) {
        throw std::runtime_error("unknown Neo Geo protection " + id);
    }
    return p;
}

void Protection::decrypt(std::map<std::string, std::vector<std::uint8_t>>& r) const {
    auto& prog = r["maincpu"];
    auto& sprites = r["sprites"];
    auto& fixed = r["fixed"];
    if (id == "sma_mslug3") {
        smaMslug3Decrypt68k(prog);
        cmc42GfxDecrypt(sprites, kMslug3GfxKey);
        cmcSfixExtract(sprites, fixed);
    } else if (id == "pcm2_mslug4") {
        cmc50M1Decrypt(r["audiocrypt"], r["audiocpu"]);
        cmc50GfxDecrypt(sprites, kMslug4GfxKey);
        cmcSfixExtract(sprites, fixed);
        pcm2Decrypt(r["adpcma"], 8);
    } else if (id == "pvc_mslug5") {
        pvcMslug5Decrypt68k(prog);
        pcm2Swap(r["adpcma"], 2);
        cmc50M1Decrypt(r["audiocrypt"], r["audiocpu"]);
        cmc50GfxDecrypt(sprites, kMslug5GfxKey);
        cmcSfixExtract(sprites, fixed);
    } else if (id == "boot_mslug3b6") {
        bootSfixDecrypt(fixed, 2);
        cmc42GfxDecrypt(sprites, kMslug3GfxKey);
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
