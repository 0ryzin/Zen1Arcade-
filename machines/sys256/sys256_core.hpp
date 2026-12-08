// SPDX-License-Identifier: GPL-3.0-or-later
//
// The boundary between Zen1 and the System 256 core (Zen1 code built against
// Play!'s PS2 core, BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip
// Desjardins). Only zen1::sys256 symbols cross it; everything Play! brings
// (its zlib, zstd, libchdr...) is made local (machines/sys256/CMakeLists.txt).
#pragma once

#include "zen1/emu/machine.hpp"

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
    // Where Play!'s own settings file goes (it is created on first use).
    std::filesystem::path settingsDir;
};

// Starts the PS2 core on its own threads (EE/IOP, GS). Returns nullptr and an
// explanation in `error` when it cannot (no OpenGL ES 3 through EGL, bad
// image...).
std::unique_ptr<emu::Machine> createCore(const CoreConfig& cfg, std::string* error);

}  // namespace zen1::sys256
