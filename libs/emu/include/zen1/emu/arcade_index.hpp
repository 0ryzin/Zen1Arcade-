// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every arcade set MAME knows (about 17,000), so a game Zen1 cannot run is still named, and the
// library can say which board it needs. Being in here means "recognised", never "supported".
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace zen1::emu {

struct ArcadeSet {
    std::string set, parent, year, manufacturer, title;
    std::string driver;                // MAME's driver, e.g. "konami/tmnt"
    std::vector<std::string> chips;    // the driver's CPUs, sound and video chips
    bool workingInMame = true;
};

std::optional<ArcadeSet> findArcadeSet(const std::string& set);
// The set a zip holds, by a checksum of one of its files, whatever the zip is called.
std::optional<ArcadeSet> identifyArcadeZip(const std::filesystem::path& zip);

// The board, readably: "Konami tmnt".
std::string arcadeHardwareName(const ArcadeSet& s);
// Whether Zen1 has a machine for this family of boards (other sets of it run).
bool arcadeBoardInZen1(const ArcadeSet& s);
// Why it does not run: the missing board and chips.
std::string arcadeReason(const ArcadeSet& s);

}  // namespace zen1::emu
