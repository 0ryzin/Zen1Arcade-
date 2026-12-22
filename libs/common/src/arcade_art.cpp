// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/arcade_art.hpp"

#include <cstdint>
#include <cstdio>
#include <string_view>
#include <unordered_map>

namespace zen1::artwork {
namespace {
#include "arcade_art_data.inc"

const std::unordered_map<std::string_view, std::string_view>& table() {
    static const auto t = [] {
        std::unordered_map<std::string_view, std::string_view> m;
        for (std::string_view l : kArt) m.emplace(l.substr(0, l.find('\t')), l);
        return m;
    }();
    return t;
}
}  // namespace

std::string arcadeArtFile(const std::string& set, const std::string& kind) {
    const int column = kind == "logos" ? 1 : kind == "flyers" ? 2 : kind == "titles" ? 3 : kind == "ingames" ? 4 : 0;
    const auto it = table().find(set);
    if (!column || it == table().end()) return {};
    std::string_view l = it->second;
    for (int i = 0; i < column; ++i) l.remove_prefix(l.find('\t') + 1);
    return std::string(l.substr(0, l.find('\t')));
}

std::string arcadeArtVersion() {
    std::uint64_t h = 1469598103934665603ull;
    for (std::string_view l : kArt)
        for (char c : l) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
    return b;
}

}  // namespace zen1::artwork
