// SPDX-License-Identifier: GPL-3.0-or-later
//
// High scores for machines that had no battery memory: the game keeps its
// table in RAM and loses it at power off. A definition says where each game's
// table is; the keeper puts the saved table back into the machine's memory
// once the game has set its own up, and saves it again when play changes it.
#pragma once

#include "zen1/high_scores.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace zen1::emu {

class Machine;

struct ScoreRange {
    std::uint32_t address;
    std::uint16_t length;
    std::uint8_t first, last;  // what the game puts in the first and last byte when it has set the table up
};

struct ScoreDefinition {
    std::vector<ScoreRange> ranges;
    std::vector<scores::Block> zero;  // the scores inside the table: zeroed for a clean start
    // The addresses come from another revision of the game: a saved table goes back only over exactly the
    // factory table it was saved with, so a wrong guess can never write into the game.
    bool exact = false;
    bool none = false;  // the machine keeps this game's scores itself
    bool empty() const { return ranges.empty(); }
};

// The definition for a MAME set or a console cartridge ("nes-<crc>"). Looked up in the user's own file (hiscore.dat
// format, for games newer than this Zen1), Zen1's additions (hiscore_extra.inc), then MAME's hiscore.dat.
ScoreDefinition scoreDefinition(const std::string& set, const std::filesystem::path& userFile = {});
// One set out of a hiscore.dat text; see docs/HIGH_SCORES.md for the lines Zen1 adds to the format.
std::optional<ScoreDefinition> parseScoreDefinition(const std::string& text, const std::string& set);
inline std::vector<ScoreRange> scoreRanges(const std::string& set) { return scoreDefinition(set).ranges; }

// The factory table with every score set to 0 (names stay); empty when Zen1 does not know which bytes are scores.
std::vector<std::uint8_t> cleanTable(const ScoreDefinition& def, const std::vector<std::uint8_t>& factory);

class HighScoreKeeper {
public:
    HighScoreKeeper(std::filesystem::path file, ScoreDefinition def);
    HighScoreKeeper(std::filesystem::path file, std::vector<ScoreRange> ranges)
        : HighScoreKeeper(std::move(file), ScoreDefinition{std::move(ranges), {}}) {}

    // After each emulated frame. somebodyPlaying: a coin or start button was pressed.
    void frame(Machine& m, bool somebodyPlaying);
    // Writes anything not yet written (leaving or restarting the game).
    void flush(Machine& m);
    // A save state replaced the RAM: the saved table goes back over it.
    void stateLoaded();

private:
    bool initialised(const Machine& m) const;
    bool mayRestore(const Machine& m, const std::vector<std::uint8_t>& table) const;
    std::vector<std::uint8_t> read(const Machine& m) const;
    std::vector<std::uint8_t> scoresOnly(const Machine& m, const std::vector<std::uint8_t>& table) const;
    void restore(Machine& m);
    void write(const Machine& m, const std::vector<std::uint8_t>& table, bool wait);

    std::filesystem::path file_;
    ScoreDefinition def_;
    std::vector<scores::Block> where_;
    std::vector<std::uint8_t> saved_;     // what goes into the machine (empty: the game's own table stays)
    std::vector<std::uint8_t> factory_;   // the table as the game sets it up
    std::vector<std::uint8_t> previous_;  // scores one frame ago
    std::vector<std::uint8_t> written_;   // scores as last saved (or as they were at the start)
    int still_ = 0;                       // frames the scores have not changed
    int since_ = 0;                       // frames since they first differed from written_
    int sinceWrite_ = 1 << 20;            // frames since the last write
    bool ready_ = false, played_ = false, kept_ = false;
    bool known_ = false;  // factory_ was seen on an earlier start, complete
};

}  // namespace zen1::emu
