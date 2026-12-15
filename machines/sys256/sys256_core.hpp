// SPDX-License-Identifier: GPL-3.0-or-later
//
// The boundary between Zen1 and the System 256 core (Zen1 code built against
// Play!'s PS2 core, BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip
// Desjardins). Only zen1::sys256 symbols cross it; everything Play! brings
// (its zlib, zstd, libchdr...) is made local (machines/sys256/CMakeLists.txt).
#pragma once

#include "zen1/emu/machine.hpp"
#include "zen1/emu/ps2.hpp"

#include <array>
#include <functional>

#include <filesystem>
#include <memory>
#include <string>

namespace zen1::sys256 {

struct CoreConfig {
    // A folder laid out as Play!'s arcade driver expects:
    //   <romDir>/<set>.zip (the security dongle) and <romDir>/<set>/<cdvdFile> (the DVD).
    std::filesystem::path romDir;
    std::string set;
    std::string title;
    std::string dongleFile;  // name of the dongle image inside the zip
    std::string cdvdFile;    // DVD image (CHD)
    std::string boot;        // e.g. "ac0:DBALOAD"
    int eeScaleNum = 1, eeScaleDen = 1;
    int width = 640, height = 480;
    // PlayStation 2 disc mode: when set, the core boots this disc image (ISO, CHD, CSO...) as a
    // PS2 console with Play!'s built-in BIOS, and the arcade fields above are ignored.
    std::filesystem::path discImage;
    double refreshHz = 59.94;  // 50.0 for PAL discs
    // Disc mode: how each player's cabinet controls drive the virtual DualShock 2, and the folder
    // that holds the memory cards (mc0, mc1 as Play! directories).
    std::array<emu::ps2::Profile, 2> pads{emu::ps2::defaultProfile(), emu::ps2::defaultProfile()};
    std::filesystem::path memoryCardDir;
    // Warnings for Zen1's log (set by the module; the core cannot reach the log itself).
    std::function<void(const std::string&)> log;
    // Where Play!'s own settings file goes (it is created on first use).
    std::filesystem::path settingsDir;
};

// Starts the PS2 core on its own threads (EE/IOP, GS). Returns nullptr and an
// explanation in `error` when it cannot (no OpenGL ES 3 through EGL, bad
// image...).
std::unique_ptr<emu::Machine> createCore(const CoreConfig& cfg, std::string* error);

}  // namespace zen1::sys256
