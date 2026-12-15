# SPDX-License-Identifier: GPL-3.0-or-later
add_subdirectory(cps1)
add_subdirectory(pacman)
add_subdirectory(galaxian)
add_subdirectory(neogeo)
add_subdirectory(c1942)
add_subdirectory(dkong)
add_subdirectory(ares)
add_subdirectory(consoles)

# Namco System 256 (Play!'s PS2 core): optional, Linux, needs EGL + OpenGL ES 3.
option(ZEN1_WITH_SYS256 "Build the Namco System 256 machine (fetches and builds Play!'s PS2 core)" OFF)
if(ZEN1_WITH_SYS256)
    add_subdirectory(sys256)
endif()

# Sammy Atomiswave (Flycast's core, loaded at run time): optional, Linux, EGL + OpenGL ES 3.
option(ZEN1_WITH_ATOMISWAVE "Build the Atomiswave machine (fetches and builds Flycast's libretro core)" OFF)
if(ZEN1_WITH_ATOMISWAVE)
    add_subdirectory(atomiswave)
endif()

# All machine modules behind the engine-wide game registry.
add_library(zen1_machines STATIC registry.cpp)
target_link_libraries(zen1_machines PUBLIC zen1::emu zen1_cps1 zen1_pacman zen1_galaxian zen1_neogeo zen1_c1942 zen1_dkong zen1_consoles)
if(ZEN1_WITH_SYS256)
    target_link_libraries(zen1_machines PUBLIC zen1_sys256)
    target_compile_definitions(zen1_machines PRIVATE ZEN1_HAVE_SYS256=1)
    # PlayStation 2 discs are a console system that runs on the same core.
    target_link_libraries(zen1_consoles PUBLIC zen1_sys256)
    target_compile_definitions(zen1_consoles PRIVATE ZEN1_HAVE_SYS256=1)
endif()
if(ZEN1_WITH_ATOMISWAVE)
    target_link_libraries(zen1_machines PUBLIC zen1_atomiswave)
    target_compile_definitions(zen1_machines PRIVATE ZEN1_HAVE_ATOMISWAVE=1)
endif()
add_library(zen1::machines ALIAS zen1_machines)
