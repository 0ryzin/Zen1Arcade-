// SPDX-License-Identifier: GPL-3.0-or-later
//
// Identifying a game for its artwork (box art, title screen, logo).
//
// Console games are matched by content: the cartridge's CRC32 (with and
// without a copier/iNES header) is looked up in the No-Intro DAT for its
// system, from libretro-database, which is downloaded once per system and
// cached. That gives the game's official name ("Super Mario World (USA)"),
// and the libretro-thumbnails collections are named after it, whatever the
// user's file is called. Arcade games are named by their MAME set.
//
// What was found is kept in Metadata/artwork-registry.toml, under the game's
// content key (the same key as its control profile), so rescans, renames
// and updates reuse it without looking again. A user's own correction
// ("override") always wins.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace zen1::artwork {

// clrmamepro DAT (No-Intro / libretro-database): CRC32 -> game name.
std::map<std::uint32_t, std::string> parseDatCrcs(const std::string& text);

// clrmamepro DAT of arcade games (libretro-database, "FBNeo - Arcade Games"): set name -> description. The
// description is what the libretro "MAME" thumbnail files are named after ("Metal Slug - Super Vehicle-001").
std::map<std::string, std::string> parseDatDescriptions(const std::string& text);

// The libretro-thumbnails file name for a game name: &*/:`<>?\|" become _.
std::string thumbnailName(const std::string& gameName);

// The libretro-database DAT name for a Zen1 console id ("snes" ->
// "Nintendo - Super Nintendo Entertainment System"); "" if none.
std::string datSystemName(const std::string& consoleId);

// The first of `crcs` found in `dat`.
std::optional<std::string> nameForCrcs(const std::map<std::uint32_t, std::string>& dat,
                                       const std::vector<std::uint32_t>& crcs);

}  // namespace zen1::artwork
