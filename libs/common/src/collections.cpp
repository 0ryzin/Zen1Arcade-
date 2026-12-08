// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/collections.hpp"

#include <cstdint>
#include <cstdio>

#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;

namespace zen1::collections {

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::string folderOf(const fs::path& gamesDir, const fs::path& file) {
    // Paths as written (symlinked games stay where the user put the link).
    std::error_code ec;
    fs::path base = fs::absolute(gamesDir, ec).lexically_normal();
    if (base.has_filename() == false) base = base.parent_path();  // "Games/"
    const fs::path f = fs::absolute(file, ec).lexically_normal();
    const fs::path rel = f.lexically_relative(base);
    if (rel.empty()) return {};
    auto it = rel.begin();
    const std::string first = it->string();
    if (first == "." || first == "..") return {};
    if (++it == rel.end()) return {};  // directly in Games
    if (first.empty() || first[0] == '.') return {};
    if (lower(first) == "bios") return {};
    return first;
}

bool isCollection(const std::string& folder, const std::vector<Member>& members) {
    if (folder.empty()) return false;
    bool any = false, allNamedLikeFolder = true;
    for (const auto& m : members) {
        if (!m.recognised) continue;
        any = true;
        if (lower(m.set) != lower(folder)) allNamedLikeFolder = false;
    }
    return any && !allNamedLikeFolder;
}

std::vector<Rect> collageLayout(int n) {
    n = std::clamp(n, 0, 4);
    switch (n) {
    case 1: return {{0, 0, 1, 1}};
    case 2: return {{0, 0, 0.5, 1}, {0.5, 0, 0.5, 1}};
    case 3: return {{0, 0, 0.5, 1}, {0.5, 0, 0.5, 0.5}, {0.5, 0.5, 0.5, 0.5}};
    case 4: return {{0, 0, 0.5, 0.5}, {0.5, 0, 0.5, 0.5}, {0, 0.5, 0.5, 0.5}, {0.5, 0.5, 0.5, 0.5}};
    default: return {};
    }
}

Rect fitInside(double imageW, double imageH, const Rect& panel) {
    if (imageW <= 0 || imageH <= 0 || panel.w <= 0 || panel.h <= 0) return panel;
    const double s = std::min(panel.w / imageW, panel.h / imageH);
    const double w = imageW * s, h = imageH * s;
    return {panel.x + (panel.w - w) / 2, panel.y + (panel.h - h) / 2, w, h};
}

std::vector<int> collageChoice(const std::vector<bool>& hasArtwork) {
    std::vector<int> out;
    for (int pass = 0; pass < 2 && out.size() < 4; ++pass)
        for (size_t i = 0; i < hasArtwork.size() && out.size() < 4; ++i)
            if (hasArtwork[i] == (pass == 0)) out.push_back(static_cast<int>(i));
    return out;
}

std::string collageKey(const std::string& collection, const std::vector<CollagePart>& parts) {
    // Two independent 64-bit FNV-1a hashes of a length-prefixed encoding (no
    // two different inputs encode the same).
    std::uint64_t a = 0xcbf29ce484222325ull, b = 0x84222325cbf29ce4ull;
    auto add = [&](const std::string& field) {
        const std::string item = std::to_string(field.size()) + ":" + field;
        for (unsigned char c : item) {
            a = (a ^ c) * 0x100000001b3ull;
            b = (b ^ static_cast<unsigned char>(c + 0x5b)) * 0x100000001b3ull;
        }
    };
    add("zen1-collage-v2");
    add(collection);
    for (const auto& p : parts) {
        add(p.set);
        add(p.title);
        add(p.artwork);
        add(std::to_string(p.artworkTime));
        add(std::to_string(p.artworkSize));
    }
    char out[21];
    std::snprintf(out, sizeof out, "%016llx%04llx", static_cast<unsigned long long>(a),
                  static_cast<unsigned long long>(b >> 48));
    return out;
}

}  // namespace zen1::collections
