#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the Zen1 System 256 probe against a pinned Play! source tree.
#   tools/sys256/build-probe.sh WORKDIR
# Then run (no window needed; Mesa's software GL is enough):
#   EGL_PLATFORM=surfaceless ZEN1_PROBE_DUMP=out/f_ ZEN1_PROBE_EVERY=120 \
#     WORKDIR/build/tools/Zen1Probe/zen1probe ARCADEROMS 120
# ARCADEROMS holds superdbz.zip (dongle) and superdbz/db1.chd (DVD).
# Optional input: ZEN1_PROBE_SCRIPT="440-443:select,480-483:start,..." (tenths of a second).
set -e
W=$(realpath "$1"); HERE=$(dirname "$(realpath "$0")")
PLAY_COMMIT=c15873b58aeaa6ae6dd0e2886b6d4804afa9c76d
mkdir -p "$W"
[ -d "$W/play" ] || git clone https://github.com/jpd002/Play-.git "$W/play"
cd "$W/play"
git checkout -q "$PLAY_COMMIT"
git submodule update --init --recursive --depth 1 deps/Framework deps/CodeGen deps/Nuanceur deps/libchdr deps/Dependencies
git apply --check "$HERE/play-zen1.patch" 2>/dev/null && git apply "$HERE/play-zen1.patch"
mkdir -p tools/Zen1Probe
cp "$HERE"/Main.cpp "$HERE"/GSH_OpenGL_Headless.* "$HERE"/CMakeLists.txt tools/Zen1Probe/
grep -q Zen1Probe CMakeLists.txt || echo 'add_subdirectory(tools/Zen1Probe)' >> CMakeLists.txt
# GLES 3 / EGL headers (Khronos) and link names for the system's Mesa libraries.
[ -d "$W/egl" ] || git clone --depth 1 https://github.com/KhronosGroup/EGL-Registry.git "$W/egl"
[ -d "$W/gl" ] || { git clone --depth 1 --filter=blob:none --sparse https://github.com/KhronosGroup/OpenGL-Registry.git "$W/gl"; git -C "$W/gl" sparse-checkout set api/GLES3 api/GLES2; }
mkdir -p "$W/gllibs"
ln -sf "$(ldconfig -p | awk '/libEGL.so.1 /{print $NF; exit}')" "$W/gllibs/libEGL.so"
ln -sf "$(ldconfig -p | awk '/libGLESv2.so.2 /{print $NF; exit}')" "$W/gllibs/libGLESv2.so"
cmake -S . -B "$W/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_PLAY=OFF -DBUILD_TESTS=OFF \
  "-DZEN1_GL_HEADERS=$W/egl/api;$W/gl/api" "-DZEN1_GL_LIBS=$W/gllibs"
ninja -C "$W/build" zen1probe
