// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which interface sound effects play, and how loud. Kept free of Qt and SDL so
// the mute and volume rules can be tested. The sound effects have their own
// switch ("Menu sounds") and their own volume ("Menu sound volume"), separate
// from the menu music and from game audio; the master volume (the cabinet's
// volume steps) scales all of them and 0 % silences everything.
#pragma once

#include <string>

namespace zen1::input {

struct SfxSettings {
    bool menuSounds = true;       // "Menu sounds": every effect except the coin
    bool insertCoinSound = true;  // "Insert Coin sounds": the coin and the attract-screen sounds
    int menuVolume = 70;          // "Menu sound volume", percent
};

// 0 = do not play. Otherwise the gain to give the effect (0..1).
inline float sfxGain(const std::string& name, const SfxSettings& s, float masterGain) {
    const bool coin = name == "coin";
    const bool attract = name == "ambience" || name == "prompt";
    if (coin) {
        if (!s.insertCoinSound && !s.menuSounds) return 0.0f;
    } else {
        if (!s.menuSounds) return 0.0f;
        if (attract && !s.insertCoinSound) return 0.0f;
    }
    const float g = static_cast<float>(s.menuVolume) / 100.0f * masterGain;
    return g > 0.0f ? g : 0.0f;
}

}  // namespace zen1::input
