// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared joystick-direction handling for every arcade machine.
//
// Zen1's cabinet has 8-way sticks. Many classic games were built for 4-way
// sticks and never expect a diagonal. This one place turns the cabinet's
// direction into what the game's own stick would have sent, whatever the
// source (arcade panel, Steam Deck, keyboard) and whatever the game. Machines
// never filter directions themselves.
#pragma once

#include <string>

namespace zen1::input {

// What the user picks, per player (and per game).
enum class JoystickMode { Automatic, FourWay, EightWay };

const char* joystickModeKey(JoystickMode m);          // "auto", "four-way", "eight-way"
const char* joystickModeLabel(JoystickMode m);        // "AUTOMATIC", "FOUR-WAY", "EIGHT-WAY"
JoystickMode joystickModeFromString(const std::string& s, JoystickMode fallback = JoystickMode::Automatic);

// What a game's own stick was.
enum class StickClass { Unknown, TwoWay, FourWay, EightWay };

struct Classification {
    StickClass stick = StickClass::Unknown;
    bool verified = false;  // checked against the original hardware's input definition
};

// Directional requirement of a game: the verified table first; otherwise the
// stick type the machine module declares ("4-way", "8-way", "2-way"), which
// stays unverified. Never guessed from the genre.
Classification classifyStick(const std::string& set, const std::string& declaredJoystick);

// Directions the game gets: 8 (as is), 4 or 2 (left/right only).
int effectiveWays(JoystickMode mode, const Classification& c);

// Per-player state machine. Call step() once for every emulated frame with
// the player's raw cabinet direction (-1/0/1 on each axis; up is -1) and use
// the result instead.
//
// Four-way arbitration: the output is always one axis. A diagonal resolves to
// the axis that was pushed most recently. While a diagonal stays held the
// axis stays put (no flicker between the two). Releasing one axis of a
// diagonal falls to the other. Pushing either axis again takes the stick
// back. A diagonal pushed from neutral keeps the axis last used (horizontal
// at the very start).
//
// Optional tap hold (off by default): a direction that is let go of again
// within `tapHoldFrames` is kept for the rest of that time, so a tap shorter
// than a game's polling is not lost. Never longer than that, never while
// another direction is pushed, and cleared at once by a new direction.
class DirectionFilter {
public:
    void setWays(int ways);                  // 8, 4 or 2
    void setTapHoldFrames(int frames);       // 0 = off (clamped to 0..8)
    int ways() const { return ways_; }
    int tapHoldFrames() const { return tapHold_; }

    void step(int& dx, int& dy);             // in: raw direction, out: filtered
    void reset();

private:
    int ways_ = 8;
    int tapHold_ = 0;
    int rawX_ = 0, rawY_ = 0;                // previous raw direction
    int axis_ = 0;                           // 0 none, 1 horizontal, 2 vertical (current owner)
    int lastAxis_ = 1;                       // last axis used, survives neutral
    int outX_ = 0, outY_ = 0;                // previous output
    int heldFrames_ = 0;                     // frames the previous output has been held
    int holdLeft_ = 0;                       // frames of tap hold still to give
};

}  // namespace zen1::input
