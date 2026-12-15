// SPDX-License-Identifier: GPL-3.0-or-later
#include "consoles.hpp"
#include "zen1/input/game_controls.hpp"
#include "zen1_test.hpp"

#include <filesystem>
#include <fstream>
#include <vector>

using namespace zen1;
using input::GameControls;

namespace {
const std::vector<std::string> kSnes = {"Y", "X", "L", "B", "A", "R"};          // Super Mario World etc.
const std::vector<std::string> kNes = {"B", "A", "Select", "B", "A", "Select"};  // both rows the same
const std::vector<std::string> kMetalSlug = {"Shoot", "Jump", "Grenade", "", "", ""};
}  // namespace

TEST("Game controls: with no profile every cabinet button presses its own game button") {
    GameControls g;
    CHECK(g.isDefault());
    const std::array<bool, 6> in{true, false, false, true, false, true};
    CHECK(g.apply(in) == in);
}

TEST("Game controls: moving an action to another button swaps it with the action that had that button") {
    GameControls g;
    // Super Mario World: B (jump) is on button 4 (LK), Y (run) on button 1 (LP). Put B on button 1.
    CHECK(g.buttonsFor("B", kSnes) == std::vector<int>{3});
    const std::string swapped = g.bindButton("B", 0, kSnes);
    CHECK_EQ(swapped, std::string("Y"));  // Y had only button 1: it takes B's old button
    CHECK(g.buttonsFor("B", kSnes) == std::vector<int>{0});
    CHECK(g.buttonsFor("Y", kSnes) == std::vector<int>{3});
    // Pressing cabinet button 1 now presses the game's B slot (slot 4), button 4 its Y slot (slot 1).
    const auto out = g.apply({true, false, false, false, false, false});
    CHECK(out[3] && !out[0]);
    const auto out2 = g.apply({false, false, false, true, false, false});
    CHECK(out2[0] && !out2[3]);
    CHECK(!g.isDefault());
    // Moving it back restores the defaults.
    g.bindButton("B", 3, kSnes);
    CHECK(g.isDefault());
}

TEST("Game controls: an action on two buttons (NES B on both rows) moves one button without a swap") {
    GameControls g;
    CHECK(GameControls::actions(kNes) == std::vector<std::string>({"B", "A", "Select"}));
    CHECK(g.buttonsFor("B", kNes) == std::vector<int>({0, 3}));
    // Put A on button 1: B keeps button 4, so nothing is swapped.
    CHECK_EQ(g.bindButton("A", 0, kNes), std::string());
    CHECK(g.buttonsFor("A", kNes) == std::vector<int>({0, 1, 4}));
    CHECK(g.buttonsFor("B", kNes) == std::vector<int>({3}));
    // Unused buttons (Metal Slug's 4-6) can be given an action as an extra button.
    GameControls m;
    CHECK(GameControls::actions(kMetalSlug) == std::vector<std::string>({"Shoot", "Jump", "Grenade"}));
    CHECK_EQ(m.bindButton("Grenade", 5, kMetalSlug), std::string());
    CHECK(m.buttonsFor("Grenade", kMetalSlug) == std::vector<int>({2, 5}));
}

TEST("Game controls: a keyboard key presses one action only; Zen1's own keys are refused") {
    GameControls g;
    CHECK_EQ(g.bindKey("b4", "Q"), std::string());
    CHECK_EQ(g.bindKey("b1", "q"), std::string("b4"));  // the same key moves, never two actions
    CHECK(g.keys.count("b4") == 0);
    CHECK_EQ(g.keys.at("b1"), std::string("q"));
    CHECK_EQ(g.bindKey("up", "W"), std::string());
    CHECK_EQ(g.bindKey("jump", "J"), std::string());  // not an action: ignored
    CHECK(g.keys.count("jump") == 0);
    for (const char* k : {"Escape", "F5", "F9", "Return", "1", "2"}) CHECK(input::reservedKey(k));
    CHECK(!input::reservedKey("Q"));
}

TEST("Game controls: profiles are saved per game, reload as saved, and reset only their own game") {
    const auto dir = std::filesystem::temp_directory_path() / "zen1-gc-test";
    std::filesystem::remove_all(dir);
    const auto smw = input::gameControlsFile(dir, "snes-1a2b3c4d");
    const auto smb = input::gameControlsFile(dir, "nes-99887766");
    CHECK(smw == dir / "controls" / "snes-1a2b3c4d.toml");
    GameControls a, b;
    a.bindButton("B", 0, kSnes);
    a.bindKey("b4", "Space");
    b.bindButton("A", 0, kNes);
    CHECK(input::saveGameControls(smw, a, "Super Mario World"));
    CHECK(input::saveGameControls(smb, b, "Super Mario Bros."));
    const auto ra = input::loadGameControls(smw);
    CHECK(ra.assign == a.assign);
    CHECK(ra.keys == a.keys);
    CHECK(input::loadGameControls(smb).assign == b.assign);  // independent
    // Reset Super Mario World: its file goes, Super Mario Bros. keeps its profile.
    CHECK(input::resetGameControls(smw));
    CHECK(input::loadGameControls(smw).isDefault());
    CHECK(input::loadGameControls(smb).assign == b.assign);
    // Saving the defaults is the same as a reset (no file left behind).
    CHECK(input::saveGameControls(smb, GameControls{}, "x"));
    CHECK(!std::filesystem::exists(smb));
    // A key that is not a plain name is refused (no writing outside the folder).
    CHECK(input::gameControlsFile(dir, "../evil").empty());
    CHECK(input::gameControlsFile(dir, "a/b").empty());
    std::filesystem::remove_all(dir);
}

TEST("Game controls: a console game's profile key follows its content, not its file name") {
    const auto dir = std::filesystem::temp_directory_path() / "zen1-gc-key";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::vector<char> rom(16 + 16384 + 8192, 0);
    const char hdr[] = {'N', 'E', 'S', 0x1a, 1, 1, 0, 0};
    std::copy(std::begin(hdr), std::end(hdr), rom.begin());
    for (size_t i = 16; i < rom.size(); ++i) rom[i] = static_cast<char>(i * 31);
    auto write = [&](const std::string& name, char tweak) {
        auto r = rom;
        r[100] = tweak;
        std::ofstream(dir / name, std::ios::binary).write(r.data(), static_cast<std::streamsize>(r.size()));
        return dir / name;
    };
    const auto a = consoles::profileKey(write("Game (USA).nes", 1));
    const auto b = consoles::profileKey(write("renamed.nes", 1));
    const auto c = consoles::profileKey(write("other.nes", 2));
    CHECK(!a.empty());
    CHECK(a.rfind("nes-", 0) == 0);
    CHECK_EQ(a, b);  // same cartridge, different name
    CHECK(a != c);   // a different cartridge
    std::filesystem::remove_all(dir);
}
