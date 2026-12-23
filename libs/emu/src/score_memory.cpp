// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/emu/score_memory.hpp"

#include "zen1/emu/machine.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/log.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace fs = std::filesystem;

namespace zen1::emu {
namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t kNeoGeoRam = 0x10000;

struct Fresh {
    Bytes ram;    // the whole backup RAM after a first start
    Bytes block;  // the game's block in it, scores at 0 where known
};

// Lets the BIOS and the game set up empty backup RAM, as on the first start in a cabinet (about 0.6 s of work).
Fresh firstStart(Machine& m, const std::string& set) {
    constexpr int kStill = 240, kNoBios = 600, kLast = 1500;
    std::vector<std::int16_t> sound;
    Bytes before;
    int still = 0;
    for (int f = 0; f < kLast; ++f) {
        m.setInput({});
        m.runFrame();
        sound.clear();
        m.takeAudio(sound);
        const auto ram = m.nvram();
        const auto at = scores::neoGeoBlock(ram);
        if (!at) {
            if (f >= kNoBios) break;
            continue;
        }
        Bytes block(ram.begin() + static_cast<long>(*at), ram.begin() + static_cast<long>(*at + scores::kNeoGeoBlock));
        still = block == before ? still + 1 : 0;
        before = std::move(block);
        const bool written = std::any_of(before.begin(), before.end(), [](std::uint8_t b) { return b != 0; });
        if (still < kStill || (!written && f + 1 < kLast)) continue;
        Fresh r{ram, before};
        if (emptyNeoGeoRanking(r.block)) log::info("high scores: " + set + " starts with an empty ranking");
        scores::cleanNeoGeo(r.ram, r.block);
        return r;
    }
    return {};
}
}  // namespace

bool emptyNeoGeoRanking(Bytes& b) {
    // Metal Slug: ten records, best first, each with a 4-byte BCD score. {first score, distance between records}.
    static constexpr std::size_t kLayouts[][2] = {{0x04, 12}, {0x0a, 10}, {0x2e, 8}};
    static constexpr std::uint8_t kBest[4] = {0x00, 0x10, 0x74, 0x00}, kTenth[4] = {0x00, 0x01, 0x56, 0x40};
    for (const auto& [first, step] : kLayouts) {
        if (b.size() < first + 10 * step || std::memcmp(&b[first], kBest, 4) != 0 || std::memcmp(&b[first + 9 * step], kTenth, 4) != 0) continue;
        for (std::size_t i = 0; i < 10; ++i) std::fill_n(b.begin() + static_cast<long>(first + i * step), 4, std::uint8_t(0));
        return true;
    }
    return false;
}

void loadScoreMemory(const fs::path& saves, const std::string& set, Machine& m) {
    const auto file = scores::memoryFile(saves, set);
    const auto mark = scores::resetMark(saves, set);
    std::error_code ec;
    auto ram = scores::readFile(file);
    bool reset = fs::exists(mark, ec);
    const bool neoGeo = m.nvram().size() >= kNeoGeoRam;
    if (ram.empty()) {
        // Written by Zen1 before high scores had their own folder: the operator settings in it are kept, its scores
        // are not (high scores start clean).
        ram = scores::readFile(saves / (set + ".nv"));
        reset = reset || !ram.empty();
        if (!ram.empty()) log::info("high scores: operator settings of " + set + " taken from the earlier save");
    }
    if (neoGeo) {
        if (!ram.empty() && !scores::neoGeoBlock(ram)) {
            if (fs::exists(file, ec)) fs::rename(file, fs::path(file.string() + ".damaged"), ec);
            ram.clear();
        }
        auto clean = scores::readFile(scores::cleanFile(saves, set));
        if (!ram.empty() && !reset && clean.size() != scores::kNeoGeoBlock) {
            // From the first build with high scores, factory scores and all: they start clean once. Set aside, not lost.
            fs::copy_file(file, fs::path(file.string() + ".previous"), fs::copy_options::overwrite_existing, ec);
            reset = true;
        }
        if (ram.empty() || (reset && clean.size() != scores::kNeoGeoBlock)) {
            auto fresh = firstStart(m, set);
            m.setNvram(Bytes(kNeoGeoRam, 0));
            m.reset();
            if (!fresh.block.empty()) {
                clean = fresh.block;
                scores::writeFileSafely(scores::cleanFile(saves, set), clean);
                if (ram.empty()) ram = std::move(fresh.ram);
            }
        }
        if (reset && !ram.empty() && scores::cleanNeoGeo(ram, clean) && scores::writeFileSafely(file, ram)) {
            fs::remove(mark, ec);
            log::info("high scores: " + set + " cleared, its operator settings kept");
        }
    }
    if (!ram.empty()) m.setNvram(ram);
}

}  // namespace zen1::emu
