// SPDX-License-Identifier: GPL-3.0-or-later
//
// PlayStation 2 discs and the cabinet -> DualShock 2 translation.
//
// A PS2 game is a disc image (.iso) the user supplies. It is identified by the
// boot file named in SYSTEM.CNF (e.g. "SLES-54161"), read from the image's
// ISO 9660 file system; nothing in the image is changed.
//
// The cabinet has, per player, one joystick and six buttons (LP MP HP / LK MK HK,
// buttons 1-6). A Profile says what each button presses on the virtual pad, plus
// optional two-button combinations for pad buttons that have no button of their
// own. The joystick drives both the D-pad and the left analogue stick (full
// deflection; diagonals push both axes). Profiles are per game and per player:
// Configurations/games/<set>.toml, keys
//   [ps2]
//   b1 = "square"   ... b6          both players
//   p1_b1 = "cross" ... p2_b6       one player (wins over b1 ... b6)
//   combos = "b3+b6=l2, b4+b5=l1"   p1_combos / p2_combos for one player; "" = none
//   combo_window = 3                frames (see Profile::comboWindow)
#pragma once

#include "zen1/emu/machine.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace zen1 {
class Settings;
}

namespace zen1::emu::ps2 {

// ---- discs ----
struct DiscInfo {
    std::string serial;  // "SLES-54161" (from "cdrom0:\SLES_541.61;1"), "" when the boot file has no serial form
    std::string bootFile;  // as written in SYSTEM.CNF, e.g. "SLES_541.61"
    std::string videoMode;  // "PAL" / "NTSC" / "" (SYSTEM.CNF VMODE)
    std::string volumeId;
};
// Reads SYSTEM.CNF from an ISO 9660 image (2048-byte sectors). nullopt (and a
// reason) when the file is not a PS2 disc image.
std::optional<DiscInfo> readDisc(const std::filesystem::path& image, std::string* error = nullptr);

struct KnownDisc {
    const char* serial;
    const char* title;
    const char* year;
    const char* publisher;
    const char* region;
};
// Discs Zen1 has a name for (and, for some, a default control profile).
const KnownDisc* findKnownDisc(const std::string& serial);

// ---- pad ----
enum class Pad : std::uint8_t { None, Cross, Circle, Square, Triangle, L1, L2, R1, R2, L3, R3, Select, Start, Count };
constexpr int kPadCount = static_cast<int>(Pad::Count);
const char* padKey(Pad p);    // "cross", "l2", "" for None
const char* padLabel(Pad p);  // "CROSS", "L2", "-"
std::optional<Pad> padFromKey(const std::string& key);

struct Combo {
    std::array<int, 2> buttons{};  // cabinet buttons, 0-5 (button 1 = 0)
    Pad output = Pad::None;
    bool operator==(const Combo&) const = default;
};

struct Profile {
    std::array<Pad, 6> button{};  // cabinet button 1-6 -> pad button
    std::vector<Combo> combos;
    // Frames a button that belongs to a combination waits for its partner before it presses its
    // own pad button (buttons in no combination are never delayed). ps2.combo_window.
    int comboWindow = 3;
    bool operator==(const Profile&) const = default;
};

// Generic layout: Square Triangle R1 / Cross Circle R2 (top row / bottom row),
// combinations L1 = buttons 2+5, L2 = buttons 3+6. Coin is Select.
Profile defaultProfile();
// The default for a disc (by serial), falling back to defaultProfile().
Profile defaultProfileFor(const std::string& serial);

// Applies ps2.* keys from a game's settings to `p` for player 0 or 1. Unknown
// values are ignored and listed in `problems`.
void applySettings(Profile& p, const Settings& s, int player, std::vector<std::string>* problems = nullptr);
std::string combosToString(const std::vector<Combo>& c);  // "b4+b5=l2, b1+b3=l1"
std::optional<std::vector<Combo>> combosFromString(const std::string& text);

struct PadState {
    std::array<bool, kPadCount> held{};
    bool up = false, down = false, left = false, right = false;
    std::uint8_t lx = 0x80, ly = 0x80;  // left stick, 0 = left/up, 0xff = right/down
    bool operator[](Pad p) const { return held[static_cast<size_t>(p)]; }
};

// One player's cabinet input -> pad, frame by frame. A combination counts when
// both its buttons go down within comboWindow frames of each other; while it
// lasts they press only the combination (not their own pad buttons), and when
// one is let go the other presses nothing until it is let go too (no stray
// attack). A button is in at most one active combination (first listed wins).
// The player button is Start; the coin button is Select.
class Translator {
public:
    explicit Translator(Profile p = defaultProfile()) : p_(std::move(p)) {}
    const Profile& profile() const { return p_; }
    PadState step(const PlayerInput& in);

private:
    enum class St : std::uint8_t { Idle, Pending, Solo, Combo, Spent };
    Profile p_;
    std::array<St, 6> st_{};
    std::array<int, 6> age_{};
    std::array<int, 6> combo_{};
};

}  // namespace zen1::emu::ps2
