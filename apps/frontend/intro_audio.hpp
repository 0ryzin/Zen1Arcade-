// SPDX-License-Identifier: GPL-3.0-or-later
//
// The intro's sound, synthesised by Zen1 itself (no sample files): a riser,
// one hit per logo letter, an impact, a neon chord pad with an arpeggio and
// a whoosh into the library. It follows the same timeline as Intro.qml,
// scaled to the chosen intro length.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

std::vector<std::int16_t> synthIntroAudio(int rate, double seconds);  // stereo, interleaved
// Short arcade sound effects: move, select, back, error, coin, start, ambience.
std::vector<std::int16_t> synthSfx(const std::string& name, int rate);
bool writeWav(const std::string& path, const std::vector<std::int16_t>& stereo, int rate);

class IntroAudioPlayer {
public:
    ~IntroAudioPlayer();
    bool play(double seconds, float gain = 1.0f);
    void fadeOut();
    void stop();

private:
    void* stream_ = nullptr;
};

// Plays the sound effects. play() only queues the request: a worker thread
// synthesises (once per effect, then cached) and opens the audio stream, so a
// slow or absent audio device can never stall a frame or a menu press.
// Overlapping sounds each get their own stream.
class SfxPlayer {
public:
    SfxPlayer();
    ~SfxPlayer();
    void play(const std::string& name, float volume = 1.0f);
    // For tests: blocks until everything queued has been handed to the device.
    void waitIdle();
    int played() const { return played_.load(); }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::atomic<int> played_{0};
};
