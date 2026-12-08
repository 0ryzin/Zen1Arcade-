// SPDX-License-Identifier: GPL-3.0-or-later
//
// Game collections: folders directly inside the Games folder group the games
// in them. The folder structure is the only record of membership; nothing is
// registered. A collection changes how the library is organised, never how a
// game is identified or started (that still goes by the game's own file).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace zen1::collections {

// The collection a file belongs to: the name of the folder directly inside
// gamesDir that holds it (at any depth below that folder), or "" for a file
// directly in gamesDir, outside gamesDir, or in a folder that never makes a
// collection (hidden folders, a "BIOS" folder).
std::string folderOf(const std::filesystem::path& gamesDir, const std::filesystem::path& file);

struct Member {
    std::string set;        // the game's set name (or Zen1's id for a console cartridge)
    bool recognised = false;  // a game Zen1 knows (runnable or not), not an unknown file
};

// Whether a folder's entries make a collection: at least one recognised game,
// and not a MAME-style per-game folder (a folder named after the one game in
// it, as in Games/sf2/sf2.zip, or Games/superdbz/ holding a DVD image).
bool isCollection(const std::string& folder, const std::vector<Member>& members);

// Collage: up to four panels in a square tile, in 0..1 units.
struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};
// 1: the whole tile; 2: left and right halves; 3: a tall left half and two
// right quarters; 4: a 2 x 2 grid. n is clamped to 0..4.
std::vector<Rect> collageLayout(int n);
// The largest rectangle of the image's shape inside `panel` (no stretching), centred.
Rect fitInside(double imageW, double imageH, const Rect& panel);
// Which games fill the panels: up to four, games with artwork first, each in
// its original (alphabetical) order. Indices into `hasArtwork`.
std::vector<int> collageChoice(const std::vector<bool>& hasArtwork);

// What a collage shows, for its cache name: the collection's name and, for
// each pictured game, its set, title and artwork file (path, size, time).
struct CollagePart {
    std::string set;
    std::string title;
    std::string artwork;          // absolute path, "" for Zen1's generated marquee
    long long artworkTime = 0;    // modification time (ms), 0 when there is no file
    long long artworkSize = 0;
};
// A 20-hex-digit name that changes whenever anything shown changes (a game
// added or removed, a cover replaced, the folder renamed), and only then.
std::string collageKey(const std::string& collection, const std::vector<CollagePart>& parts);

}  // namespace zen1::collections
