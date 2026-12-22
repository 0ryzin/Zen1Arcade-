# SPDX-License-Identifier: GPL-3.0-or-later
#
# Namco System 256 on Play!'s PS2 core (BSD-2-Clause, Copyright (c) 2006-2026
# Jean-Philip Desjardins, github.com/jpd002/Play-), Linux only for now.
#
# Play! is fetched at a pinned commit, patched (tools/sys256/play-zen1.patch)
# and built as its own project together with Zen1's glue (core/). The result
# is merged into one relocatable object whose symbols are all made local except
# zen1::sys256::*, like the ares cores: Play!'s zlib, zstd, lzma and libchdr
# never meet the copies the rest of Zen1 uses.
include(ExternalProject)
find_package(Threads REQUIRED)

set(PLAY_COMMIT c15873b58aeaa6ae6dd0e2886b6d4804afa9c76d)
set(ZEN1_PLAY_SOURCE "" CACHE PATH "Use this Play! source tree (already patched) instead of fetching it")
set(SYS256_GL_HEADERS "" CACHE STRING "extra include folders with EGL/ and GLES3/ (when the -dev packages are missing)")
set(SYS256_GL_LIBS "" CACHE STRING "extra folder with libEGL.so / libGLESv2.so link names")

set(CORE_BIN ${CMAKE_CURRENT_BINARY_DIR}/core-build)
if(ZEN1_PLAY_SOURCE)
    set(PLAY_SRC ${ZEN1_PLAY_SOURCE})
    set(play_download DOWNLOAD_COMMAND "")
else()
    set(PLAY_SRC ${CMAKE_CURRENT_BINARY_DIR}/play-src)
    set(play_download
        DOWNLOAD_COMMAND ${CMAKE_COMMAND} -DDIR=${PLAY_SRC} -DCOMMIT=${PLAY_COMMIT}
                         -DPATCH=${PROJECT_SOURCE_DIR}/tools/sys256/play-zen1.patch
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/fetch_play.cmake)
endif()

string(REPLACE ";" "|" gl_headers "${SYS256_GL_HEADERS}")
ExternalProject_Add(sys256_core_ext
    ${play_download}
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/core
    BINARY_DIR ${CORE_BIN}
    LIST_SEPARATOR |
    CMAKE_ARGS
        -G ${CMAKE_GENERATOR}
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DCMAKE_CXX_FLAGS=-fno-gnu-unique
        -DPLAY_SRC=${PLAY_SRC}
        -DZEN1_INCLUDES=${PROJECT_SOURCE_DIR}/libs/emu/include
        -DZEN1_GL_HEADERS=${gl_headers}
        -DZEN1_GL_LIBS=${SYS256_GL_LIBS}
    BUILD_COMMAND ${CMAKE_COMMAND} --build ${CORE_BIN} --target zen1_sys256_core
    INSTALL_COMMAND ""
    BUILD_ALWAYS ON
    # All of them, so a change in Play! alone is merged again too.
    BUILD_BYPRODUCTS ${CORE_BIN}/libzen1_sys256_core.a ${CORE_BIN}/Source/libPlayCore.a ${CORE_BIN}/gs/GSH_OpenGL/libgsh_opengl.a)

set(isolated ${CMAKE_CURRENT_BINARY_DIR}/zen1_sys256.o)
add_custom_command(
    OUTPUT ${isolated}
    COMMAND ${CMAKE_COMMAND} -DBIN=${CORE_BIN} -DOUT=${isolated} -DLD=${CMAKE_LINKER} -DOBJCOPY=${CMAKE_OBJCOPY}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/merge_core.cmake
    DEPENDS sys256_core_ext ${CORE_BIN}/libzen1_sys256_core.a ${CORE_BIN}/Source/libPlayCore.a ${CORE_BIN}/gs/GSH_OpenGL/libgsh_opengl.a ${CMAKE_CURRENT_SOURCE_DIR}/merge_core.cmake
    COMMENT "Isolating the System 256 core")
add_custom_target(sys256_isolated DEPENDS ${isolated})

add_library(zen1_sys256 STATIC sys256_module.cpp ${isolated})
add_dependencies(zen1_sys256 sys256_isolated)
set_source_files_properties(${isolated} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_include_directories(zen1_sys256 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zen1_sys256 PUBLIC zen1::emu PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
if(SYS256_GL_LIBS)
    target_link_directories(zen1_sys256 INTERFACE ${SYS256_GL_LIBS})
endif()
find_package(BZip2 REQUIRED)
target_link_libraries(zen1_sys256 INTERFACE EGL GLESv2 BZip2::BZip2)
target_compile_definitions(zen1_sys256 INTERFACE ZEN1_HAVE_SYS256=1)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE-Play.txt DESTINATION share/doc/zen1-arcade)
