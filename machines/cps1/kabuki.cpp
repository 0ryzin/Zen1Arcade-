// SPDX-License-Identifier: GPL-3.0-or-later
// See kabuki.hpp (algorithm from MAME's kabuki.cpp, BSD-3-Clause, Nicola Salmoria).
#include "kabuki.hpp"

#include <algorithm>

namespace zen1::cps1 {
namespace {

int swapPairs(int src, int k0, int k1, int k2, int k3, int select) {
    if (select & (1 << (k0 & 7))) src = (src & 0xfc) | ((src & 0x01) << 1) | ((src & 0x02) >> 1);
    if (select & (1 << (k1 & 7))) src = (src & 0xf3) | ((src & 0x04) << 1) | ((src & 0x08) >> 1);
    if (select & (1 << (k2 & 7))) src = (src & 0xcf) | ((src & 0x10) << 1) | ((src & 0x20) >> 1);
    if (select & (1 << (k3 & 7))) src = (src & 0x3f) | ((src & 0x40) << 1) | ((src & 0x80) >> 1);
    return src;
}
int bitswap1(int src, int key, int select) { return swapPairs(src, key, key >> 4, key >> 8, key >> 12, select); }
int bitswap2(int src, int key, int select) { return swapPairs(src, key >> 12, key >> 8, key >> 4, key, select); }
int rotate(int src) { return ((src & 0x7f) << 1) | ((src & 0x80) >> 7); }

}  // namespace

std::uint8_t kabukiDecodeByte(std::uint8_t in, const KabukiKey& k, int select) {
    const int lo = select & 0xff, hi = (select >> 8) & 0xff;
    int s = bitswap1(in, static_cast<int>(k.swap1 & 0xffff), lo);
    s = bitswap2(rotate(s), static_cast<int>(k.swap1 >> 16), lo);
    s = rotate(s ^ k.xorKey);
    s = bitswap2(s, static_cast<int>(k.swap2 & 0xffff), hi);
    s = bitswap1(rotate(s), static_cast<int>(k.swap2 >> 16), hi);
    return static_cast<std::uint8_t>(s);
}

void kabukiDecodeCps1(std::vector<std::uint8_t>& rom, std::vector<std::uint8_t>& opcodes, const KabukiKey& k) {
    opcodes.assign(0x8000, 0xff);
    const int n = static_cast<int>(std::min<std::size_t>(0x8000, rom.size()));
    for (int a = 0; a < n; ++a) {
        const std::uint8_t v = rom[static_cast<std::size_t>(a)];
        opcodes[static_cast<std::size_t>(a)] = kabukiDecodeByte(v, k, kabukiOpcodeSelect(a, k));
        rom[static_cast<std::size_t>(a)] = kabukiDecodeByte(v, k, kabukiDataSelect(a, k));
    }
}

}  // namespace zen1::cps1
