// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/emu/high_score_keeper.hpp"

#include "zen1/emu/machine.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/log.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>

namespace zen1::emu {
namespace {
constexpr int kBootStill = 30;    // the game has finished setting the table up
constexpr int kOtherStill = 300;  // ...also when it is not the factory table seen before
constexpr int kPlayStill = 60;    // a new score has settled
constexpr int kPlayLatest = 300;  // ...or has been changing for this long; also the least time between two writes

struct Entry {
    const char* set;
    std::uint16_t first, count;
};
#include "hiscore_data.inc"
constexpr const char* kExtra =
#include "hiscore_extra.inc"
    ;

ScoreDefinition builtIn(const std::string& set) {
    const auto* end = std::end(kEntries);
    const auto* e = std::lower_bound(std::begin(kEntries), end, set, [](const Entry& x, const std::string& s) { return x.set < s; });
    if (e == end || set != e->set) return {};
    return {{kRanges + e->first, kRanges + e->first + e->count}, {}};
}
bool bcd(std::uint8_t b) { return (b >> 4) < 10 && (b & 15) < 10; }
}  // namespace

std::optional<ScoreDefinition> parseScoreDefinition(const std::string& text, const std::string& set) {
    ScoreDefinition def;
    bool mine = false, inRows = false, found = false;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        line = line.substr(0, line.find(';'));
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.erase(line.begin());
        if (line.empty()) continue;
        if (line[0] != '@') {  // "set:", several in a row share the rows that follow
            if (inRows && found) return def;
            if (inRows) mine = false;
            inRows = false;
            if (line == set + ":") mine = found = true;
            continue;
        }
        inRows = true;
        if (!mine) continue;
        std::vector<std::string> f;
        std::istringstream row(line.substr(1));
        for (std::string x; std::getline(row, x, ',');) f.push_back(x);
        const auto hex = [&](std::size_t i, unsigned long max) -> std::optional<std::uint32_t> {
            char* end = nullptr;
            if (i >= f.size() || f[i].empty()) return std::nullopt;
            const unsigned long v = std::strtoul(f[i].c_str(), &end, 16);
            if (*end || v > max) return std::nullopt;
            return static_cast<std::uint32_t>(v);
        };
        if (f.size() == 1 && f[0] == "exact") {
            def.exact = true;
        } else if (f.size() == 1 && f[0] == "none") {
            def.none = true;
        } else if (f.size() == 2 && f[0] == "as") {  // the addresses of another set
            def.ranges = builtIn(f[1]).ranges;
        } else if (f.size() == 3 && f[0] == "zero" && hex(1, 0xffffff) && hex(2, 0xffff)) {
            def.zero.push_back({*hex(1, 0xffffff), *hex(2, 0xffff)});
        } else if (f.size() == 6 && f[0] == ":maincpu" && f[1] == "program" && hex(2, 0xffffff) && hex(3, 0xffff) && *hex(3, 0xffff) > 0 &&
                   hex(4, 0xff) && hex(5, 0xff)) {
            def.ranges.push_back({*hex(2, 0xffffff), static_cast<std::uint16_t>(*hex(3, 0xffff)), static_cast<std::uint8_t>(*hex(4, 0xff)),
                                  static_cast<std::uint8_t>(*hex(5, 0xff))});
        } else {
            log::warn("high scores: line not understood for " + set + ": " + line);
            return std::nullopt;  // half a definition is worse than none
        }
    }
    return found ? std::optional(def) : std::nullopt;
}

ScoreDefinition scoreDefinition(const std::string& set, const std::filesystem::path& userFile) {
    if (!userFile.empty()) {
        const auto d = scores::readFile(userFile);
        if (auto def = parseScoreDefinition(std::string(d.begin(), d.end()), set); def && !def->empty()) return *def;
    }
    auto def = parseScoreDefinition(kExtra, set).value_or(ScoreDefinition{});
    if (def.empty() && !def.none) def.ranges = builtIn(set).ranges;
    return def;
}

std::vector<std::uint8_t> cleanTable(const ScoreDefinition& def, const std::vector<std::uint8_t>& factory) {
    std::size_t size = 0;
    for (const auto& r : def.ranges) size += r.length;
    if (factory.size() != size || size == 0) return {};
    auto t = factory;
    if (!def.zero.empty()) {
        std::size_t at = 0;
        for (const auto& r : def.ranges) {
            for (const auto& z : def.zero)
                for (std::uint32_t a = z.address; a < z.address + z.length; ++a)
                    if (a >= r.address && a < r.address + r.length) t[at + a - r.address] = 0;
            at += r.length;
        }
        return t;
    }
    // Capcom's Street Fighter II table: records of score (4 bytes, BCD), name (3), space, best first. Taken for
    // one only when every byte agrees, with the "high score" on screen (4 bytes) equal to the first.
    const std::size_t len = def.ranges[0].length, records = (len + 1) / 8;
    if ((len % 8 != 0 && len % 8 != 7) || records < 5) return {};
    for (std::size_t i = 0; i < records; ++i) {
        const auto* r = &factory[i * 8];
        for (int k = 0; k < 4; ++k)
            if (!bcd(r[k])) return {};
        for (int k = 4; k < 7; ++k)
            if (!((r[k] >= 'A' && r[k] <= 'Z') || r[k] == '.' || r[k] == ' ')) return {};
        if (i * 8 + 7 < len && r[7] != ' ') return {};
        if (i && std::memcmp(r - 8, r, 4) < 0) return {};
    }
    std::size_t at = len;
    bool top = false;
    for (std::size_t i = 1; i < def.ranges.size(); at += def.ranges[i++].length)
        if (def.ranges[i].length == 4 && std::memcmp(&factory[at], &factory[0], 4) == 0) {
            std::fill(&t[at], &t[at] + 4, std::uint8_t(0));
            top = true;
        }
    if (!top) return {};
    for (std::size_t i = 0; i < records; ++i) std::fill(&t[i * 8], &t[i * 8] + 4, std::uint8_t(0));
    return t;
}

HighScoreKeeper::HighScoreKeeper(std::filesystem::path file, ScoreDefinition def) : file_(std::move(file)), def_(std::move(def)) {
    for (const auto& r : def_.ranges) where_.push_back({r.address, r.length});
    if (where_.empty()) return;
    if (auto t = scores::readTable(file_, where_)) {
        saved_ = std::move(t->scores);
        factory_ = std::move(t->factory);
        kept_ = true;
    } else if (auto f = scores::readTable(scores::factoryFile(file_), where_)) {
        factory_ = std::move(f->scores);  // after a reset: the scores went, what the game sets up is still known
        known_ = true;
    }
    if (kept_ && !factory_.empty()) known_ = true;
}

bool HighScoreKeeper::initialised(const Machine& m) const {
    for (const auto& r : def_.ranges) {
        std::uint8_t a = 0, b = 0;
        if (!m.peekRam(r.address, a) || !m.peekRam(r.address + r.length - 1u, b) || a != r.first || b != r.last) return false;
    }
    return !def_.ranges.empty();
}

// Is this the moment to write into the game's memory? The check bytes are only two per range; the whole
// factory table, once Zen1 has seen it, is far surer.
bool HighScoreKeeper::mayRestore(const Machine& m, const std::vector<std::uint8_t>& table) const {
    // The first screens show the table: it has to be back before the game draws them. The factory table is known
    // to the byte, so the moment it appears is the moment. Not so when it is all one value (Pac-Man: no score yet):
    // RAM looks like that during the game's own memory test too, which a write would fail.
    const auto now = scoresOnly(m, table);
    const bool plain = std::all_of(now.begin(), now.end(), [&](std::uint8_t b) { return b == now[0]; });
    const bool factory = !factory_.empty() && now == scoresOnly(m, factory_);
    if (known_ && factory && !plain) return true;
    if (!kept_ && still_ >= 1 && !cleanTable(def_, table).empty()) return true;  // a clean start, for the same reason
    if (still_ < kBootStill) return false;
    if (!kept_) return true;  // nothing to put back yet: this only learns the factory table
    if (factory_.empty()) return !def_.exact;
    return factory || (!def_.exact && still_ >= kOtherStill);
}

std::vector<std::uint8_t> HighScoreKeeper::read(const Machine& m) const {
    std::vector<std::uint8_t> v;
    for (const auto& r : def_.ranges)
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
    for (const auto& r : def_.ranges) {
        if (!m.displayRam(r.address)) v.insert(v.end(), table.begin() + static_cast<long>(at), table.begin() + static_cast<long>(at + r.length));
        at += r.length;
    }
    return v.empty() ? table : v;
}

void HighScoreKeeper::restore(Machine& m) {
    std::size_t at = 0;
    for (const auto& r : def_.ranges)
        for (std::uint32_t i = 0; i < r.length; ++i) m.pokeRam(r.address + i, saved_[at++]);
}

void HighScoreKeeper::write(const Machine& m, const std::vector<std::uint8_t>& table, bool wait) {
    const auto now = scoresOnly(m, table);
    // One value everywhere: RAM being cleared or tested, not a score table.
    if (std::all_of(now.begin(), now.end(), [&](std::uint8_t b) { return b == now[0]; }) && (now.size() > 8 || now[0] == 0)) return;
    if (wait) scores::finishBackground();
    const auto work = [file = file_, t = scores::Table{where_, table, factory_}] {
        if (scores::writeTable(file, t)) log::info("high scores: saved " + file.filename().string());
        else log::warn("high scores: could not write " + file.string());
    };
    if (wait) work();
    else if (!scores::inBackground(work)) return;  // the last one is still being written: next frame again
    since_ = 0;
    sinceWrite_ = 0;
    saved_ = table;
    written_ = now;
    kept_ = true;
}

void HighScoreKeeper::frame(Machine& m, bool somebodyPlaying) {
    if (somebodyPlaying) played_ = true;
    if (def_.empty()) return;
    ++sinceWrite_;
    const auto table = read(m);
    auto now = scoresOnly(m, table);
    still_ = now == previous_ ? still_ + 1 : 0;
    previous_ = now;
    // The game set its factory table up again in the middle of a session (it restarted itself, or the test menu was
    // left): that is not a new score.
    const bool restarted = ready_ && played_ && !factory_.empty() && still_ >= kBootStill && now == scoresOnly(m, factory_) && now != written_;
    if (!ready_ || !played_ || restarted) {
        // Until somebody plays, the saved table wins: games set their table up more than once while
        // starting (RAM test, then the factory scores), and each time it goes back.
        if (!restarted && (!initialised(m) || (now != written_ && !mayRestore(m, table)))) return;
        if (now == written_) return;
        if (!kept_) {  // no score yet: the game starts with an empty table where Zen1 knows how
            if (table != factory_) {
                factory_ = table;
                scores::writeTable(scores::factoryFile(file_), {where_, factory_, {}});
            }
            saved_ = cleanTable(def_, factory_);
            if (!saved_.empty()) log::info("high scores: " + file_.stem().string() + " starts with an empty table");
        }
        if (!saved_.empty() && now != scoresOnly(m, saved_)) {
            restore(m);
            if (kept_ && !ready_) log::info("high scores: restored " + file_.filename().string());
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
    ++since_;
    if (sinceWrite_ >= kPlayLatest && (since_ >= kPlayLatest || still_ >= kPlayStill)) write(m, table, false);
}

void HighScoreKeeper::flush(Machine& m) {
    if (!ready_ || !played_) return;
    const auto table = read(m);
    if (!factory_.empty() && scoresOnly(m, table) == scoresOnly(m, factory_)) return;
    if (scoresOnly(m, table) != written_) write(m, table, true);
    scores::finishBackground();
}

void HighScoreKeeper::stateLoaded() {
    ready_ = played_ = false;
    written_.clear();
    still_ = since_ = 0;
}

}  // namespace zen1::emu
