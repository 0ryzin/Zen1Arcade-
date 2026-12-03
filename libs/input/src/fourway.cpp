// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/input/fourway.hpp"

#include <algorithm>
#include <cstring>

namespace zen1::input {

const char* joystickModeKey(JoystickMode m) {
    switch (m) {
        case JoystickMode::FourWay: return "four-way";
        case JoystickMode::EightWay: return "eight-way";
        default: return "auto";
    }
}

const char* joystickModeLabel(JoystickMode m) {
    switch (m) {
        case JoystickMode::FourWay: return "FOUR-WAY";
        case JoystickMode::EightWay: return "EIGHT-WAY";
        default: return "AUTOMATIC";
    }
}

JoystickMode joystickModeFromString(const std::string& s, JoystickMode fallback) {
    if (s == "auto" || s == "automatic") return JoystickMode::Automatic;
    if (s == "four-way" || s == "4-way" || s == "4" || s == "four") return JoystickMode::FourWay;
    if (s == "eight-way" || s == "8-way" || s == "8" || s == "eight") return JoystickMode::EightWay;
    return fallback;
}

namespace {

struct Entry {
    const char* set;
    StickClass stick;
};

// Verified against the original input definitions (MAME's pacman.cpp and
// dkong.cpp: PORT_4WAY on every direction; galaxian.cpp: PORT_2WAY; the
// Capcom CPS-1/CPS-2 panels: PORT_8WAY). Extend it only with games whose
// definition has been read, never from the genre.
const Entry kVerified[] = {
    {"pacman", StickClass::FourWay},   {"puckman", StickClass::FourWay},  {"mspacman", StickClass::FourWay},
    {"dkong", StickClass::FourWay},
    {"galaxian", StickClass::TwoWay},  {"galaxiana", StickClass::TwoWay}, {"galaxianm", StickClass::TwoWay},
    {"galaxiant", StickClass::TwoWay}, {"superg", StickClass::TwoWay},
    {"sf2", StickClass::EightWay},     {"sf2ce", StickClass::EightWay},   {"sf2hf", StickClass::EightWay},
    {"ssf2", StickClass::EightWay},    {"ssf2t", StickClass::EightWay},
};

StickClass fromDeclared(const std::string& j) {
    if (j.rfind("4", 0) == 0) return StickClass::FourWay;
    if (j.rfind("2", 0) == 0) return StickClass::TwoWay;
    if (j.rfind("8", 0) == 0) return StickClass::EightWay;
    return StickClass::Unknown;
}

}  // namespace

Classification classifyStick(const std::string& set, const std::string& declared) {
    for (const auto& e : kVerified)
        if (set == e.set) return {e.stick, true};
    return {fromDeclared(declared), false};
}

int effectiveWays(JoystickMode mode, const Classification& c) {
    switch (mode) {
        case JoystickMode::FourWay: return 4;
        case JoystickMode::EightWay: return 8;
        case JoystickMode::Automatic: break;
    }
    switch (c.stick) {
        case StickClass::FourWay: return 4;
        case StickClass::TwoWay: return 2;
        default: return 8;  // eight-way and unknown keep the cabinet's own directions
    }
}

void DirectionFilter::setWays(int ways) {
    const int w = ways == 4 || ways == 2 ? ways : 8;
    if (w != ways_) reset();
    ways_ = w;
}

void DirectionFilter::setTapHoldFrames(int frames) {
    tapHold_ = std::clamp(frames, 0, 8);
    if (tapHold_ == 0) holdLeft_ = 0;
}

void DirectionFilter::reset() {
    rawX_ = rawY_ = 0;
    axis_ = 0;
    lastAxis_ = 1;
    outX_ = outY_ = 0;
    heldFrames_ = 0;
    holdLeft_ = 0;
}

void DirectionFilter::step(int& dx, int& dy) {
    dx = std::clamp(dx, -1, 1);
    dy = std::clamp(dy, -1, 1);
    if (ways_ == 8) {
        rawX_ = dx; rawY_ = dy; outX_ = dx; outY_ = dy;
        return;
    }
    const int inX = dx, inY = dy;
    if (ways_ == 2) {
        dy = 0;
    } else {
        if (dx != 0 && dy != 0) {
            const bool newX = dx != rawX_;
            const bool newY = dy != rawY_;
            if (newX && !newY) axis_ = 1;
            else if (newY && !newX) axis_ = 2;
            else if (axis_ == 0 || (newX && newY)) axis_ = lastAxis_;  // from neutral: keep the axis last used
            // else: both held, neither new: the axis stays
            if (axis_ == 1) dy = 0; else dx = 0;
        } else if (dx != 0) {
            axis_ = 1;
        } else if (dy != 0) {
            axis_ = 2;
        } else {
            axis_ = 0;
        }
        if (axis_ != 0) lastAxis_ = axis_;
    }
    rawX_ = inX; rawY_ = inY;

    // Tap hold: only ever extends a direction that has just gone neutral.
    if (tapHold_ > 0) {
        if (dx != 0 || dy != 0) {
            holdLeft_ = 0;
        } else if ((outX_ != 0 || outY_ != 0) && heldFrames_ < tapHold_) {
            holdLeft_ = tapHold_ - heldFrames_;
        }
        if (dx == 0 && dy == 0 && holdLeft_ > 0) {
            dx = outX_; dy = outY_;
            --holdLeft_;
        }
    }
    if (dx == outX_ && dy == outY_ && (dx != 0 || dy != 0)) ++heldFrames_;
    else heldFrames_ = (dx != 0 || dy != 0) ? 1 : 0;
    outX_ = dx; outY_ = dy;
}

}  // namespace zen1::input
