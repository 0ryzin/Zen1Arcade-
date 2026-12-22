// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which file of libretro-thumbnails' "MAME" collection shows an arcade game Zen1 runs. Built from the
// collection's real file list, so nothing is guessed from the title: Pac-Man's logo, for instance,
// is filed under "Pac-Man (Coleco, rev. 29)".
#pragma once

#include <string>

namespace zen1::artwork {

// kind: "logos", "flyers", "titles", "ingames". The file name without ".png", or "".
std::string arcadeArtFile(const std::string& set, const std::string& kind);
// Changes when the list does: pictures not found with an older list are then looked for again.
std::string arcadeArtVersion();

}  // namespace zen1::artwork
