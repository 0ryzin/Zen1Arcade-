# SPDX-License-Identifier: GPL-3.0-or-later
#
# Sammy Atomiswave on Flycast's core (github.com/flyinghead/flycast), Linux only.
# Flycast is fetched at a pinned commit and built as its libretro library
# (OpenGL ES, no Vulkan); Zen1's engine loads it from <prefix>/lib/zen1.
# ZEN1_FLYCAST_CORE=<path> skips the fetch and uses an already built library.
include(ExternalProject)
set(FLYCAST_COMMIT 3ca60892cc2d852cec41a49f9398ec0cf22ed15b)
set(ZEN1_FLYCAST_CORE "" CACHE FILEPATH "Use this flycast_libretro.so instead of building Flycast")

add_library(zen1_atomiswave STATIC atomiswave_module.cpp)
target_include_directories(zen1_atomiswave PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zen1_atomiswave PUBLIC zen1::emu PRIVATE zen1::common ${CMAKE_DL_LIBS})
if(SYS256_GL_HEADERS)
    target_include_directories(zen1_atomiswave PRIVATE ${SYS256_GL_HEADERS})
endif()
if(SYS256_GL_LIBS)
    target_link_directories(zen1_atomiswave INTERFACE ${SYS256_GL_LIBS})
endif()
target_link_libraries(zen1_atomiswave INTERFACE EGL GLESv2)

if(ZEN1_FLYCAST_CORE)
    set(core ${ZEN1_FLYCAST_CORE})
else()
    set(src ${CMAKE_CURRENT_BINARY_DIR}/flycast-src)
    set(core ${CMAKE_CURRENT_BINARY_DIR}/flycast-build/flycast_libretro.so)
    ExternalProject_Add(flycast_ext
        GIT_REPOSITORY https://github.com/flyinghead/flycast.git
        GIT_TAG ${FLYCAST_COMMIT}
        GIT_SHALLOW OFF
        GIT_SUBMODULES_RECURSE ON
        # Shows the battery-backed SRAM to Zen1 (high scores). Reverse first: the step may run again on a patched tree.
        PATCH_COMMAND sh -c "git apply -R --check ${CMAKE_CURRENT_SOURCE_DIR}/flycast-zen1.patch 2>/dev/null || git apply ${CMAKE_CURRENT_SOURCE_DIR}/flycast-zen1.patch"
        SOURCE_DIR ${src}
        BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/flycast-build
        CMAKE_ARGS -G ${CMAKE_GENERATOR} -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DLIBRETRO=ON -DUSE_GLES=ON -DUSE_VULKAN=OFF -DUSE_HOST_LIBZIP=OFF -DUSE_LUA=OFF
            -DUSE_BREAKPAD=OFF -DUSE_OPENMP=OFF -DUSE_ALSA=OFF -DUSE_PULSEAUDIO=OFF -DUSE_LIBAO=OFF
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS ${core})
    add_dependencies(zen1_atomiswave flycast_ext)
endif()
install(FILES ${core} DESTINATION lib/zen1 RENAME flycast_libretro.so)
