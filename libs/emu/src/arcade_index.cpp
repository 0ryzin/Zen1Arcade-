// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/emu/arcade_index.hpp"
#include "zen1/emu/zip.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <unordered_map>

namespace zen1::emu {
namespace {

#include "arcade_index_data.inc"

struct Row {
    std::string_view line;
    std::string_view field(int n) const {
        size_t at = 0;
        for (; n > 0; --n) {
            at = line.find('\t', at);
            if (at == std::string_view::npos) return {};
            ++at;
        }
        const size_t end = line.find('\t', at);
        return line.substr(at, end == std::string_view::npos ? end : end - at);
    }
};

struct Index {
    std::vector<Row> drivers;
    std::unordered_map<std::string_view, Row> bySet;
    std::unordered_map<std::uint32_t, Row> byCrc;  // parents win, their files are in every clone's zip
    Index() {
        auto lines = [](std::string_view s, auto&& fn) {
            while (!s.empty()) {
                const size_t e = s.find('\n');
                fn(Row{s.substr(0, e)});
                if (e == std::string_view::npos) break;
                s.remove_prefix(e + 1);
            }
        };
        lines(kDrivers, [&](Row r) { drivers.push_back(r); });
        bySet.reserve(20000);
        for (const char* chunk : kSets)
            lines(chunk, [&](Row r) {
                bySet.emplace(r.field(0), r);
                const auto crc = r.field(6);
                if (crc.empty()) return;
                const auto v = static_cast<std::uint32_t>(std::strtoul(std::string(crc).c_str(), nullptr, 16));
                auto [it, fresh] = byCrc.emplace(v, r);
                if (!fresh && r.field(1).empty()) it->second = r;
            });
    }
    ArcadeSet make(const Row& r) const {
        ArcadeSet s;
        s.set = r.field(0);
        s.parent = r.field(1);
        s.year = r.field(2);
        s.manufacturer = r.field(3);
        s.title = r.field(4);
        s.workingInMame = r.field(7) != "1";
        const auto d = static_cast<size_t>(std::atoi(std::string(r.field(5)).c_str()));
        if (d < drivers.size()) {
            s.driver = drivers[d].field(0);
            std::string_view c = drivers[d].field(1);
            while (!c.empty()) {
                const size_t e = c.find(' ');
                s.chips.emplace_back(c.substr(0, e));
                if (e == std::string_view::npos) break;
                c.remove_prefix(e + 1);
            }
        }
        return s;
    }
};

const Index& index() {
    static const Index i;
    return i;
}

}  // namespace

std::optional<ArcadeSet> findArcadeSet(const std::string& set) {
    const auto it = index().bySet.find(set);
    if (it == index().bySet.end()) return std::nullopt;
    return index().make(it->second);
}

std::optional<ArcadeSet> identifyArcadeZip(const std::filesystem::path& zip) {
    ZipArchive z;
    if (!z.open(zip)) return std::nullopt;
    std::optional<ArcadeSet> clone;
    for (const auto& e : z.entries()) {
        const auto it = index().byCrc.find(e.crc);
        if (it == index().byCrc.end()) continue;
        auto s = index().make(it->second);
        if (!s.parent.empty()) return s;  // a clone's own file says more than one it shares with its parent
        if (!clone) clone = std::move(s);
    }
    return clone;
}

std::string arcadeHardwareName(const ArcadeSet& s) {
    const size_t slash = s.driver.find('/');
    if (slash == std::string::npos) return "Arcade";
    std::string maker = s.driver.substr(0, slash);
    if (maker == "misc" || maker == "shared" || maker == "bootleg") maker = "arcade";
    if (maker.size() <= 3) std::transform(maker.begin(), maker.end(), maker.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    else maker[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(maker[0])));
    return maker + " " + s.driver.substr(slash + 1) + " board";
}

bool arcadeBoardInZen1(const ArcadeSet& s) {
    static const char* const list[] = {"capcom/cps1",    "capcom/cps2",    "capcom/1942",          "pacman/pacman",
                                       "galaxian/galaxian", "nintendo/dkong", "snk/neogeo", "sega/dc_atomiswave", "namco/namcops2"};
    return std::any_of(std::begin(list), std::end(list), [&](const char* d) { return s.driver == d; });
}

std::string arcadeReason(const ArcadeSet& s) {
    if (!s.workingInMame) return "Recognised, but nobody has this game fully working yet: MAME marks it as not working (" + s.driver + ")";
    if (arcadeBoardInZen1(s))
        return "Recognised. Zen1 runs other games of this board family (" + s.driver +
               "), but this version needs something it does not have yet, such as a different board layout or protection";
    // Chips Zen1's own arcade machines already use.
    static const char* const have[] = {"M68000", "Z80", "YM2151", "YM2203", "YM2610", "AY8910", "AY8912", "YM2149",
                                       "OKIM6295", "QSOUND", "NAMCO_WSG", "NAMCO", "I8255", "I8255A", "I8035"};
    std::string missing, present;
    for (const auto& c : s.chips) {
        auto& to = std::any_of(std::begin(have), std::end(have), [&](const char* h) { return c == h; }) ? present : missing;
        to += (to.empty() ? "" : ", ") + c;
    }
    std::string r = "Recognised, but Zen1 does not emulate its hardware yet: the " + arcadeHardwareName(s);
    if (!missing.empty()) r += ". Chips on boards of this family still to be added: " + missing;
    if (!present.empty()) r += ". Already in Zen1: " + present;
    return r;
}

}  // namespace zen1::emu
