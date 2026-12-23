// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/emu/high_score_keeper.hpp"

#include "zen1/emu/machine.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/log.hpp"

#include <algorithm>
#include <utility>

namespace zen1::emu {
namespace {
constexpr int kBootStill = 30;   // the game has finished setting the table up
constexpr int kPlayStill = 60;   // a new score has settled
constexpr int kPlayLatest = 300; // ...or has been changing for this long

struct Entry {
    const char* set;
    std::uint16_t first, count;
};
#include "hiscore_data.inc"
}  // namespace

std::vector<ScoreRange> scoreRanges(const std::string& set) {
    const auto* end = std::end(kEntries);
    const auto* e = std::lower_bound(std::begin(kEntries), end, set, [](const Entry& x, const std::string& s) { return x.set < s; });
    if (e == end || set != e->set) return {};
    return {kRanges + e->first, kRanges + e->first + e->count};
}

HighScoreKeeper::HighScoreKeeper(std::filesystem::path file, std::vector<ScoreRange> ranges)
    : file_(std::move(file)), ranges_(std::move(ranges)) {
    for (const auto& r : ranges_) size_ += r.length;
    if (auto t = scores::readTable(file_, size_)) saved_ = std::move(*t);
}

bool HighScoreKeeper::initialised(const Machine& m) const {
    for (const auto& r : ranges_) {
        std::uint8_t a = 0, b = 0;
        if (!m.peekRam(r.address, a) || !m.peekRam(r.address + r.length - 1u, b) || a != r.first || b != r.last) return false;
    }
    return !ranges_.empty();
}

std::vector<std::uint8_t> HighScoreKeeper::read(const Machine& m) const {
    std::vector<std::uint8_t> v;
    v.reserve(size_);
    for (const auto& r : ranges_)
        for (std::uint32_t i = 0; i < r.length; ++i) {
            std::uint8_t b = 0;
            m.peekRam(r.address + i, b);
            v.push_back(b);
        }
    return v;
}

// The table without the copies of it that are on screen: what the screen shows
// changes all the time and must not count as a new score.
std::vector<std::uint8_t> HighScoreKeeper::scoresOnly(const Machine& m, const std::vector<std::uint8_t>& table) const {
    std::vector<std::uint8_t> v;
    std::size_t at = 0;
    for (const auto& r : ranges_) {
        if (!m.displayRam(r.address)) v.insert(v.end(), table.begin() + static_cast<long>(at), table.begin() + static_cast<long>(at + r.length));
        at += r.length;
    }
    return v.empty() ? table : v;
}

void HighScoreKeeper::restore(Machine& m) {
    std::size_t at = 0;
    for (const auto& r : ranges_)
        for (std::uint32_t i = 0; i < r.length; ++i) m.pokeRam(r.address + i, saved_[at++]);
}

void HighScoreKeeper::write(const Machine& m, const std::vector<std::uint8_t>& table) {
    const auto now = scoresOnly(m, table);
    // All zero: RAM being cleared (a reset or a self test), not a score table.
    if (std::all_of(now.begin(), now.end(), [](std::uint8_t b) { return b == 0; })) return;
    if (!scores::writeTable(file_, table)) {
        log::warn("high scores: could not write " + file_.string());
        return;
    }
    saved_ = table;
    written_ = now;
    log::info("high scores: saved " + file_.filename().string());
}

void HighScoreKeeper::frame(Machine& m, bool somebodyPlaying) {
    if (somebodyPlaying) played_ = true;
    if (ranges_.empty()) return;
    const auto table = read(m);
    auto now = scoresOnly(m, table);
    still_ = now == previous_ ? still_ + 1 : 0;
    previous_ = now;
    if (!ready_ || !played_) {
        // Until somebody plays, the saved table wins: games set their table up more than once while
        // starting (RAM test, then the factory scores), and each time it goes back.
        if (still_ < kBootStill || !initialised(m)) return;
        if (!saved_.empty() && now != scoresOnly(m, saved_)) {
            restore(m);
            if (!ready_) log::info("high scores: restored " + file_.filename().string());
            now = scoresOnly(m, saved_);
            previous_ = now;
        }
        written_ = now;
        ready_ = true;
        return;
    }
    if (now == written_) {
        since_ = 0;
        return;
    }
    if (++since_ >= kPlayLatest || still_ >= kPlayStill) {
        write(m, table);
        since_ = 0;
    }
}

void HighScoreKeeper::flush(Machine& m) {
    if (!ready_ || !played_) return;
    const auto table = read(m);
    if (scoresOnly(m, table) != written_) write(m, table);
}

void HighScoreKeeper::stateLoaded() {
    ready_ = played_ = false;
    still_ = since_ = 0;
}

}  // namespace zen1::emu
