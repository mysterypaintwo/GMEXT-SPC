#!/bin/sh
# SPDX-License-Identifier: MIT
# Rebuilds the native libraries and copies them into the GameMaker extension.
# Runs on macOS. Usage: build.sh [target]...      (default: all of them)
#   mac        needs Xcode's command line tools and CMake
#   windows    needs CMake and mingw-w64
#   linux      needs Docker
#   linux-arm  needs Zig (brew install zig, or set ZIG to its path)
#   web        needs Zig                          HTML5 and GX.games
#   android    needs the Android NDK; set ANDROID_NDK_HOME to its path
#   apple      needs Xcode with the iOS and tvOS platforms
#   copy       builds nothing, only does what is done at the end every time:
#              gives the sound effects demo the same extension, script and player
set -eu
cd "$(dirname "$0")"
dest=../spc_gml/extensions/SPC
sources="src/apu.cpp src/sdsp.cpp src/spc_file.cpp src/loudness.cpp src/loop_finder.cpp src/seek_job.cpp src/sfx_mixer.cpp src/audio_device.cpp src/gm_api.cpp"
# Has the extension play the sound itself, on its own thread. The web version does that in web.js.
device="-DSPC_AUDIO_DEVICE"
flags="-std=c++17 -O2 -fvisibility=hidden -fvisibility-inlines-hidden"
zig=${ZIG:-zig}

# apple_library <iOS or tvOS> <device sdk> <simulator sdk> <minimum version flag>
apple_library() {
  out=build/$1
  rm -rf "build/${1:?}"
  for sdk in "$2" "$3"; do
    mkdir -p "$out/$sdk"
    archs="-arch arm64"
    min=$4
    if [ "$sdk" = "$3" ]; then
      archs="$archs -arch x86_64"
      min=$(echo "$4" | sed "s/$2/$3/")
    fi
    for source in $sources src/platform/apple.mm; do
      # shellcheck disable=SC2086
      xcrun --sdk "$sdk" clang++ -x objective-c++ $flags $device $archs "$min" -fobjc-arc -c "$source" -o "$out/$sdk/$(basename "$source").o"
    done
    xcrun --sdk "$sdk" libtool -static -o "$out/$sdk/libSPC.a" "$out/$sdk"/*.o
  done
  xcodebuild -create-xcframework -library "$out/$2/libSPC.a" -library "$out/$3/libSPC.a" -output "$out/libSPC.xcframework"
  mkdir -p "$dest/$1SourceFromMac"
  (cd "$out" && zip -qrX libSPC.zip libSPC.xcframework)
  mv "$out/libSPC.zip" "$dest/$1SourceFromMac/"
}

[ $# -gt 0 ] || set -- mac windows linux linux-arm web android apple
for target in "$@"; do
  [ "$target" = copy ] || mkdir -p "build/$target"
  # shellcheck disable=SC2086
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
    # An old Debian keeps the glibc requirement low.
    docker run --rm --platform linux/amd64 -v "$PWD":/src -w /src gcc:9-buster \
      g++ $flags $device -pthread -fPIC -shared -static-libstdc++ -static-libgcc -s $sources -ldl -lm -o build/linux/SPC.so
    cp build/linux/SPC.so "$dest/" ;;
  linux-arm)
    $zig c++ -target aarch64-linux-gnu.2.17 $flags $device -pthread -fPIC -shared -s $sources -ldl -lm -o build/linux-arm/SPC_arm64.so
    $zig c++ -target arm-linux-gnueabihf.2.17 $flags $device -pthread -fPIC -shared -s $sources -ldl -lm -o build/linux-arm/SPC_arm.so
    cp build/linux-arm/SPC_arm64.so build/linux-arm/SPC_arm.so "$dest/" ;;
  web)
    $zig c++ -target wasm32-wasi -mexec-model=reactor $flags -fno-exceptions -DSPC_NO_THREADS -s \
      $sources src/platform/web.cpp -o build/web/spc.wasm \
      $(grep -oE 'web_[a-z_]+\(|__spc_native_[a-z_]+' src/platform/web.js | tr -d '(' | grep -vE 'native_web|_monitor_' |
        sort -u | sed 's/^/-Wl,--export=/')
    python3 - build/web/spc.wasm src/platform/web.js "$dest/SPC.js" <<'PYTHON'
import base64, sys
wasm, template, out = sys.argv[1:]
code = base64.b64encode(open(wasm, "rb").read()).decode()
text = open(template, encoding="utf-8").read().replace("@WASM@", code)
open(out, "w", encoding="utf-8").write(text)
PYTHON
    ;;
  android)
    tools=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
    for abi in arm64-v8a:aarch64-linux-android21 armeabi-v7a:armv7a-linux-androideabi21 x86_64:x86_64-linux-android21; do
      out=build/android/${abi%%:*}
      mkdir -p "$out" "$dest/AndroidSource/libs/${abi%%:*}"
      # 16 KB pages: required by newer Android versions.
      "$tools/clang++" --target="${abi#*:}" $flags $device -fPIC -shared -static-libstdc++ -s -Wl,-z,max-page-size=16384 \
        -Wl,--no-undefined $sources src/platform/android.cpp -ldl -lm -o "$out/libSPC.so"
      cp "$out/libSPC.so" "$dest/AndroidSource/libs/${abi%%:*}/"
    done ;;
  apple)
    apple_library iOS iphoneos iphonesimulator -miphoneos-version-min=12.0
    apple_library tvOS appletvos appletvsimulator -mappletvos-version-min=12.0 ;;
  copy) ;;
  *) echo "unknown target: $target" >&2; exit 1 ;;
  esac
done

for project in spc_sfx_demo zdoi_sound_test; do
  for part in extensions/SPC scripts/SPC_Functions objects/obj_spc_player; do
    rm -rf "../$project/${part:?}"
    mkdir -p "../$project/$part"
    cp -R "../spc_gml/$part/" "../$project/$part/"
  done
done
