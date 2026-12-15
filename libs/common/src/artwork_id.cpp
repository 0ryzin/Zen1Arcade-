// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/artwork_id.hpp"

#include <cctype>
#include <cstdlib>

namespace zen1::artwork {

namespace {
// The quoted string after `key` in `s` from `pos` (stops at the end of the block).
std::string quotedAfter(const std::string& s, size_t pos, size_t end, const std::string& key) {
    for (size_t at = s.find(key, pos); at != std::string::npos && at < end; at = s.find(key, at + 1)) {
        // A whole word: preceded by space/tab/newline/'('.
        if (at > 0 && !std::isspace(static_cast<unsigned char>(s[at - 1])) && s[at - 1] != '(') continue;
        size_t q = at + key.size();
        while (q < end && std::isspace(static_cast<unsigned char>(s[q]))) ++q;
        if (q >= end || s[q] != '"') continue;
        const size_t close = s.find('"', q + 1);
        if (close == std::string::npos || close > end) return {};
        return s.substr(q + 1, close - q - 1);
    }
    return {};
}
}  // namespace

std::map<std::uint32_t, std::string> parseDatCrcs(const std::string& text) {
    std::map<std::uint32_t, std::string> out;
    size_t pos = 0;
    while ((pos = text.find("game (", pos)) != std::string::npos) {
        // The block ends at the next "game (" (or the end): rom lines sit inside it.
        size_t end = text.find("\ngame (", pos + 6);
        if (end == std::string::npos) end = text.size();
        const std::string name = quotedAfter(text, pos + 6, end, "name");
        for (size_t r = text.find("rom (", pos); r != std::string::npos && r < end; r = text.find("rom (", r + 5)) {
            const size_t c = text.find(" crc ", r);
            if (c == std::string::npos || c > end) break;
            const std::uint32_t crc = static_cast<std::uint32_t>(std::strtoul(text.c_str() + c + 5, nullptr, 16));
            if (!name.empty() && !out.count(crc)) out[crc] = name;
        }
        pos = end;
    }
    return out;
}

std::map<std::string, std::string> parseDatDescriptions(const std::string& text) {
    std::map<std::string, std::string> out;
    auto quoted = [](const std::string& block, const char* key) -> std::string {
        const size_t at = block.find(key);
        if (at == std::string::npos) return {};
        const size_t b = at + std::char_traits<char>::length(key);
        const size_t e = block.find('"', b);
        return e == std::string::npos ? std::string() : block.substr(b, e - b);
    };
    size_t pos = text.find("game (");
    while (pos != std::string::npos) {
        const size_t next = text.find("\ngame (", pos + 6);
        const std::string block = text.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        const std::string name = quoted(block, "name \"");  // the game's own name comes first (rom lines follow)
        const std::string desc = quoted(block, "description \"");
        if (!name.empty() && !desc.empty()) out.emplace(name, desc);
        pos = next == std::string::npos ? next : next + 1;
    }
    return out;
}

std::string thumbnailName(const std::string& n) {
    std::string out = n;
    for (auto& c : out)
        if (std::string("&*/:`<>?\\|\"").find(c) != std::string::npos) c = '_';
    return out;
}

std::string datSystemName(const std::string& id) {
    static const std::map<std::string, std::string> kNames = {
        {"nes", "Nintendo - Nintendo Entertainment System"},
        {"snes", "Nintendo - Super Nintendo Entertainment System"},
        {"gb", "Nintendo - Game Boy"},
        {"gbc", "Nintendo - Game Boy Color"},
        {"gba", "Nintendo - Game Boy Advance"},
        {"n64", "Nintendo - Nintendo 64"},
        {"sms", "Sega - Master System - Mark III"},
        {"gg", "Sega - Game Gear"},
        {"sg1000", "Sega - SG-1000"},
        {"md", "Sega - Mega Drive - Genesis"},
        {"32x", "Sega - 32X"},
        {"pce", "NEC - PC Engine - TurboGrafx 16"},
        {"a2600", "Atari - 2600"},
        {"a7800", "Atari - 7800"},
    };
    auto it = kNames.find(id);
    return it == kNames.end() ? std::string() : it->second;
}

std::optional<std::string> nameForCrcs(const std::map<std::uint32_t, std::string>& dat,
                                       const std::vector<std::uint32_t>& crcs) {
    for (auto c : crcs)
        if (auto it = dat.find(c); it != dat.end()) return it->second;
    return std::nullopt;
}

}  // namespace zen1::artwork
