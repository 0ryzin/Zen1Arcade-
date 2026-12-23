# SPDX-License-Identifier: GPL-3.0-or-later
find_package(ZLIB REQUIRED)
add_library(zen1_emu STATIC src/zip.cpp src/roms.cpp src/known_games.cpp src/arcade_index.cpp src/switch_package.cpp src/ps2.cpp src/high_score_keeper.cpp
    src/score_memory.cpp)
target_include_directories(zen1_emu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(zen1_emu PUBLIC zen1::common ZLIB::ZLIB)
add_library(zen1::emu ALIAS zen1_emu)
