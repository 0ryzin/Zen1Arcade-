// SPDX-License-Identifier: GPL-3.0-or-later
//
// High scores for boards that had no battery memory: the game keeps its table
// in RAM and loses it at power off. MAME's hiscore.dat says where each game's
// table is; this keeper puts the saved table back once the game has set its
// own up, and saves it again when play changes it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace zen1::emu {

class Machine;

struct ScoreRange {
    std::uint32_t address;
    std::uint16_t length;
    std::uint8_t first, last;  // what the game puts in the first and last byte when it has set the table up
};

// Empty: hiscore.dat has no entry for the set (or the board keeps its own).
std::vector<ScoreRange> scoreRanges(const std::string& set);

class HighScoreKeeper {
public:
    HighScoreKeeper(std::filesystem::path file, std::vector<ScoreRange> ranges);

    // After each emulated frame. somebodyPlaying: a coin or start button was pressed.
    void frame(Machine& m, bool somebodyPlaying);
    // Writes anything not yet written (leaving or restarting the game).
    void flush(Machine& m);
    // A save state replaced the RAM: the saved table goes back over it.
    void stateLoaded();

private:
    bool initialised(const Machine& m) const;
    std::vector<std::uint8_t> read(const Machine& m) const;
    std::vector<std::uint8_t> scoresOnly(const Machine& m, const std::vector<std::uint8_t>& table) const;
    void restore(Machine& m);
    void write(const Machine& m, const std::vector<std::uint8_t>& table);

    std::filesystem::path file_;
    std::vector<ScoreRange> ranges_;
    std::size_t size_ = 0;
    std::vector<std::uint8_t> saved_;     // the file's table (empty: none yet)
    std::vector<std::uint8_t> previous_;  // scores one frame ago
    std::vector<std::uint8_t> written_;   // scores as last saved (or as the game set them up)
    int still_ = 0;                       // frames the scores have not changed
    int since_ = 0;                       // frames since they first differed from written_
    bool ready_ = false, played_ = false;
};

}  // namespace zen1::emu
