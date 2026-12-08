// SPDX-License-Identifier: GPL-3.0-or-later
// Namco System 256 (Play!'s PS2 core): only in builds with ZEN1_WITH_SYS256.
#include "zen1/emu/games.hpp"
#include "zen1/emu/known_games.hpp"
#include "zen1_test.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>

using namespace zen1;

#ifdef ZEN1_HAVE_SYS256
TEST("System 256: Super Dragon Ball Z is a supported game, and says which files it still needs") {
    const auto* g = emu::findGame("superdbz");
    CHECK(g != nullptr);
    if (!g) return;
    CHECK_EQ(g->system, std::string("Namco System 256"));
    CHECK(g->bios.empty());  // Play!'s core boots the games without the System 256 boot ROM
    const auto dir = std::filesystem::temp_directory_path() / "zen1-sys256-empty";
    std::filesystem::create_directories(dir);
    const auto missing = emu::missingRomFiles("superdbz", dir);
    CHECK(std::any_of(missing.begin(), missing.end(), [](const std::string& m) { return m.find("db1verb.ic002") != std::string::npos; }));
    CHECK(std::any_of(missing.begin(), missing.end(), [](const std::string& m) { return m.find("db1.chd") != std::string::npos; }));
    std::string err;
    CHECK(emu::createMachine("superdbz", dir, &err) == nullptr);
    CHECK(err.find("db1.chd") != std::string::npos);
    std::filesystem::remove_all(dir);
}

// Runs before the booting test: EGL, once loaded in this process, ignores the broken-driver setting.
TEST("System 256 (real files, optional): with no usable graphics driver the machine reports why instead of aborting the engine") {
    const char* dir = std::getenv("ZEN1_SYS256_ROMS");
    if (!dir) return;
    const pid_t pid = fork();  // a child, so a crash (the bug this guards against: SIGABRT) is visible as a signal
    if (pid == 0) {
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", "/nonexistent", 1);
        setenv("EGL_PLATFORM", "none", 1);
        std::string err;
        auto m = emu::createMachine("superdbz", dir, &err);
        _exit(!m && err.find("graphics could not start") != std::string::npos ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

TEST("System 256 (real files, optional): Super Dragon Ball Z boots in lockstep with Zen1's frames, with picture and sound") {
    // ZEN1_SYS256_ROMS: a folder with the dongle zip and superdbz/db1.chd. Needs EGL + OpenGL ES 3.
    const char* dir = std::getenv("ZEN1_SYS256_ROMS");
    if (!dir) return;
    std::string err;
    auto m = emu::createMachine("superdbz", dir, &err);
    CHECK(m != nullptr);
    if (!m) return;
    const auto v = m->video();
    std::vector<std::int16_t> audio;
    long lit = 0;
    for (int f = 1; f <= 1500; ++f) {
        m->runFrame();
        m->takeAudio(audio);
    }
    for (int i = 0; i < v.width * v.height; ++i) lit += (m->frame()[i] & 0xffffff) > 0x101010;
    CHECK(lit > 10000);  // the boot logos (Crafts & Meister) are on screen by 25 s
    // One runFrame() is one emulated frame: 25 s of 44.1 kHz stereo.
    const double seconds = static_cast<double>(audio.size()) / 2.0 / 44100.0;
    CHECK(std::fabs(seconds - 1500.0 / 60.0) < 0.5);
}
#else
TEST("System 256: without the machine (ZEN1_WITH_SYS256=OFF) the game is listed as not supported") {
    CHECK(emu::findGame("superdbz") == nullptr);
    CHECK(emu::findKnownGame("superdbz") != nullptr);
}
#endif
