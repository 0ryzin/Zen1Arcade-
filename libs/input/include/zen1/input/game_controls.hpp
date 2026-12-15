// SPDX-License-Identifier: GPL-3.0-or-later
//
// Per-game control profiles: which cabinet button presses which of the game's
// own actions, and optional keyboard keys, saved separately for every game.
//
// Every machine (arcade or console core) sees the same cabinet input: the
// stick and six buttons in "slots" 1-6, whose meaning is the game's
// (Metal Slug: Shoot, Jump, Grenade; Super Mario World: Y, X, L / B, A, R).
// A profile says, for each cabinet button (1-6, as set for each player under
// Controls), which slot it presses, so moving an action to another button
// works the same for a cabinet panel, a USB pad, the Steam Deck or the
// keyboard, for both players, without touching the player's own button
// setup. Keyboard keys can be added per action.
//
// Stored in Configurations/controls/<key>.toml, where the key identifies the
// game by content (see profileKey in machines/consoles and the library
// scan): renaming or moving the file, rescans and updates keep the profile.
//   [controls]
//   title = "Super Mario World"      for people reading the file
//   button1 = 4                      cabinet button 1 presses slot 4 (0 = nothing)
//   key_b4 = "Q"                     keyboard Q presses slot 4 (SDL key names)
//   key_up = "W"
// No file (or no [controls] section) means the game's default controls.
#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace zen1::input {

struct GameControls {
    // Cabinet button c (0-5) presses game slot assign[c] (0-5), or nothing (-1).
    std::array<int, 6> assign{0, 1, 2, 3, 4, 5};
    // Action key ("b1".."b6" for slots, "up" "down" "left" "right") -> SDL key name.
    std::map<std::string, std::string> keys;

    bool isDefault() const;
    // The game's button slots pressed by these cabinet buttons.
    std::array<bool, 6> apply(const std::array<bool, 6>& cabinet) const;

    // `names`: the game's name for each slot ("" = unused). Two slots with the same
    // name are one action (the NES's B on both rows), shown and moved together.
    static std::vector<std::string> actions(const std::vector<std::string>& names);
    // Cabinet buttons (0-5) that currently press the action.
    std::vector<int> buttonsFor(const std::string& action, const std::vector<std::string>& names) const;
    // Makes cabinet button c press `action`. If that leaves the action it had with no
    // button, the two are swapped (it gets this action's previous buttons). Returns the
    // action swapped with, or "".
    std::string bindButton(const std::string& action, int c, const std::vector<std::string>& names);
    // Gives `action` (a slot "b1".."b6" or a direction) the key; a key already used by
    // another action moves to this one (returned), so one key never presses two actions.
    std::string bindKey(const std::string& action, const std::string& key);
    void clearKey(const std::string& action) { keys.erase(action); }
};

// Keys Zen1 itself uses while a game runs (Esc, F5, F9, Enter, 1, 2): never for a game action.
bool reservedKey(const std::string& sdlKeyName);
// "b3" for slot 2.
std::string slotKey(int slot);
// The slot of the first name equal to `action`, or -1.
int slotOf(const std::string& action, const std::vector<std::string>& names);

GameControls loadGameControls(const std::filesystem::path& file);
bool saveGameControls(const std::filesystem::path& file, const GameControls& c, const std::string& title,
                      std::string* error = nullptr);
// Back to the game's defaults: removes this game's profile file, nothing else.
bool resetGameControls(const std::filesystem::path& file, std::string* error = nullptr);
// Configurations/controls/<key>.toml; "" when the key is empty or unsafe.
std::filesystem::path gameControlsFile(const std::filesystem::path& configsDir, const std::string& key);

}  // namespace zen1::input
