// SPDX-License-Identifier: GPL-3.0-or-later
// The interface sound effects: original synthesis, quiet levels, and playback
// that never blocks the caller (run with SDL_AUDIO_DRIVER=dummy).
#include "intro_audio.hpp"
#include "zen1_test.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cmath>

namespace {
int peak(const std::vector<std::int16_t>& v) {
    int p = 0;
    for (auto s : v) p = std::max(p, std::abs(static_cast<int>(s)));
    return p;
}
}  // namespace

TEST("SFX: every effect is synthesised, non-silent and not clipped into noise") {
    for (const char* n : {"move", "select", "back", "error", "coin", "start", "ambience", "prompt"}) {
        const auto pcm = synthSfx(n, 48000);
        CHECK(pcm.size() >= 48000u / 4 * 2);
        CHECK(peak(pcm) > 500);
        CHECK(peak(pcm) <= 30000);
    }
}

TEST("SFX: the Insert Coin prompt and the idle bleep are quieter than a menu confirmation") {
    const int sel = peak(synthSfx("select", 48000));
    CHECK(peak(synthSfx("prompt", 48000)) < sel);
    CHECK(peak(synthSfx("ambience", 48000)) < sel);
}

TEST("SFX: synthesis is deterministic (no sample files, same sound every time)") {
    CHECK(synthSfx("coin", 48000) == synthSfx("coin", 48000));
}

TEST("SFX: play() returns at once and never waits for the audio device") {
    setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    SfxPlayer p;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i) p.play(i % 2 ? "move" : "coin", 0.5f);
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(ms < 20.0);   // 20 calls; synthesis and device opening happen on the worker
    p.waitIdle();
    CHECK(p.played() > 0);
}

TEST("SFX: with no usable audio device playing is silent and harmless") {
    setenv("SDL_AUDIO_DRIVER", "nonexistent-driver", 1);
    SfxPlayer p;
    p.play("move", 1.0f);
    p.waitIdle();       // returns; nothing crashes or hangs
    CHECK(true);
}
