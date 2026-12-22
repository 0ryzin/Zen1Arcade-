# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds Play!'s PS2 core (BSD-2-Clause, Copyright (c) 2006-2026 Jean-Philip
# Desjardins) with Zen1's System 256 glue, as its own CMake project, so
# Play!'s settings never touch the rest of Zen1. Driven by
# machines/sys256/CMakeLists.txt (ExternalProject).
cmake_minimum_required(VERSION 3.18)
project(zen1_sys256_core C CXX)

set(PLAY_SRC "" CACHE PATH "Play! source tree (patched with tools/sys256/play-zen1.patch)")
set(ZEN1_INCLUDES "" CACHE STRING "Zen1 include folders (machine interface)")
set(ZEN1_GL_HEADERS "" CACHE STRING "extra folders with EGL/ and GLES3/ headers")
set(ZEN1_GL_LIBS "" CACHE STRING "extra folder with libEGL.so and libGLESv2.so")

set(CMAKE_MODULE_PATH ${PLAY_SRC}/deps/Dependencies/cmake-modules ${CMAKE_MODULE_PATH})
include(Header)
set(CMAKE_CXX_STANDARD 20)  # Zen1's machine interface; Play! builds as C++20 too
set(PROJECT_LIBS)
add_definitions(-DPLAY_VERSION="zen1")
include(PrecompiledHeader)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(USE_GLES ON CACHE BOOL "Use GLES" FORCE)
set(ENABLE_AMAZON_S3 OFF CACHE BOOL "" FORCE)  # disc images from S3: not used, and it needs OpenSSL
if(ZEN1_GL_LIBS)
    link_directories(${ZEN1_GL_LIBS})
endif()

add_subdirectory(${PLAY_SRC}/Source ${CMAKE_CURRENT_BINARY_DIR}/Source)
# Play!'s known fixes per PS2 game (rounding, idle loops, patches), compiled in.
file(READ ${PLAY_SRC}/GameConfig.xml gameconfig_xml)
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/zen1_gameconfig.inc CONTENT "R\"ZEN1XML(${gameconfig_xml})ZEN1XML\"\n")
target_include_directories(PlayCore PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_definitions(PlayCore PRIVATE ZEN1_EMBEDDED_GAMECONFIG)
if(NOT TARGET nlohmann_json)
    add_subdirectory(${PLAY_SRC}/deps/Dependencies/nlohmann_json ${CMAKE_CURRENT_BINARY_DIR}/nlohmann_json EXCLUDE_FROM_ALL)
endif()
add_subdirectory(${PLAY_SRC}/Source/gs/GSH_OpenGL ${CMAKE_CURRENT_BINARY_DIR}/gs/GSH_OpenGL)
if(ZEN1_GL_HEADERS)
    target_include_directories(Framework_OpenGl PUBLIC ${ZEN1_GL_HEADERS})
endif()

add_library(zen1_sys256_core STATIC sys256_core.cpp ${PLAY_SRC}/Source/ui_shared/arcadedrivers/NamcoSys246Driver.cpp)
target_include_directories(zen1_sys256_core PRIVATE ${PLAY_SRC}/Source ${PLAY_SRC}/Source/gs/GSH_OpenGL
    ${CMAKE_CURRENT_SOURCE_DIR}/.. ${ZEN1_INCLUDES} ${ZEN1_GL_HEADERS})
target_link_libraries(zen1_sys256_core PUBLIC gsh_opengl PlayCore nlohmann_json)

# Every static library the core needs, in one list, for the merge step.
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/libs.txt CONTENT "$<TARGET_FILE:zen1_sys256_core>\n")
