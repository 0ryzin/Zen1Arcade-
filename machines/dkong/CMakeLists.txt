# SPDX-License-Identifier: GPL-3.0-or-later
add_library(zen1_dkong STATIC dkong.cpp i8035.cpp dk_analog.cpp)
target_include_directories(zen1_dkong PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zen1_dkong PUBLIC zen1::emu PRIVATE zen1_z80)
