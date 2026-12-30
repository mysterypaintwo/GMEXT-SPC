#!/bin/sh
# SPDX-License-Identifier: MIT
# Rebuilds the native libraries and copies them into the GameMaker extension.
# Usage: build.sh [mac] [windows] [linux]      (default: all three)
#   mac      needs Xcode's command line tools and CMake
#   windows  needs CMake and mingw-w64
#   linux    needs Docker
set -eu
cd "$(dirname "$0")"
dest=../spc_gml/extensions/SPC

[ $# -gt 0 ] || set -- mac windows linux
for target in "$@"; do
  case $target in
  mac)
    cmake -S . -B build/mac -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
    cmake --build build/mac
    cp build/mac/libSPC.dylib "$dest/" ;;
  windows)
    cmake -S . -B build/windows -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++
    cmake --build build/windows
    cp build/windows/SPC_x64.dll "$dest/" ;;
  linux)
    mkdir -p build/linux
    # An old Debian keeps the glibc requirement low.
    docker run --rm --platform linux/amd64 -v "$PWD":/src -w /src gcc:9-buster \
      g++ -std=c++17 -O2 -pthread -fPIC -shared -fvisibility=hidden -static-libstdc++ -static-libgcc -s \
      src/apu.cpp src/sdsp.cpp src/spc_file.cpp src/loudness.cpp src/gm_api.cpp -o build/linux/SPC.so
    cp build/linux/SPC.so "$dest/" ;;
  *) echo "unknown target: $target" >&2; exit 1 ;;
  esac
done
