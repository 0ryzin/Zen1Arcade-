// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace zen1::emu {

// A game Zen1 recognises but its engine cannot run yet.
struct KnownGame {
    std::string set;
    std::string title;
    std::string year;
    std::string manufacturer;
    std::string hardware;
    int players = 2;
    std::string joystick;
    int buttons = 0;
    std::string bios;     // BIOS set the game needs, if any
    std::string missing;  // what Zen1's engine lacks for it
};

const std::vector<KnownGame>& knownGames();
const KnownGame* findKnownGame(const std::string& set);

// The BIOS set a zip holds, recognised by its files' CRCs whatever the zip is
// called ("Neo Geo.zip" as well as neogeo.zip): "neogeo", "qsound", "sys256",
// or "" when it holds none of them. Only for zips that are not a game: a
// non-merged game set also carries BIOS files.
std::string biosSetInZip(const std::filesystem::path& zip);

}  // namespace zen1::emu
