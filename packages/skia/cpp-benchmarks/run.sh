#!/bin/sh
# Builds and runs the host-side benchmarks (macOS): they link the Skia and
# Dawn binaries the package ships for macOS and the Hermes that CocoaPods
# installs for the example app.
#
#   yarn bench-cpp [--nodes N] [--animated N] [--frames N]
#
# SKIA_INCLUDE, DAWN_INCLUDE, SKIA_LIBS, DAWN_LIB, HERMES (a hermes-engine
# destroot: include/ and Library/Frameworks/macosx) and REACT_NATIVE override
# the locations below.
set -e
cd "$(dirname "$0")/.."
if [ "$(uname)" != Darwin ]; then
  echo "The benchmarks link the macOS binaries: run them on a Mac." >&2
  exit 1
fi
SKIA_INCLUDE="${SKIA_INCLUDE:-cpp/skia}"
DAWN_INCLUDE="${DAWN_INCLUDE:-cpp/dawn/include}"
SKIA_LIBS="${SKIA_LIBS:-libs/macos}"
DAWN_LIB="${DAWN_LIB:-libs/dawn/apple/libwebgpu_dawn.xcframework/macos-arm64_x86_64/libwebgpu_dawn.a}"
REACT_NATIVE="${REACT_NATIVE:-$(node -p "require('path').dirname(require.resolve('react-native/package.json'))")}"
if [ -z "$HERMES" ]; then
  for pods in ../../apps/example/ios/Pods ../../apps/example-macos/macos/Pods; do
    if [ -d "$pods/hermes-engine/destroot/Library/Frameworks/macosx" ]; then
      HERMES="$pods/hermes-engine/destroot"
      break
    fi
  done
fi
if [ -z "$HERMES" ]; then
  echo "Hermes for macOS was not found: run pod install in apps/example, or set HERMES." >&2
  exit 1
fi
HERMES="$(cd "$HERMES" && pwd)"
CXX="${CXX:-clang++}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
for benchmark in cpp-benchmarks/*.cpp; do
  name="$(basename "$benchmark" .cpp)"
  # shellcheck disable=SC2046
  "$CXX" -std=c++20 -O2 -DNDEBUG \
    -DSK_GRAPHITE=1 -DSK_RELEASE=1 -DSK_IMAGE_READ_PIXELS_DISABLE_LEGACY_API=1 \
    -DSK_DISABLE_LEGACY_SHAPER_FACTORY=1 \
    -I cpp -I cpp/api -I cpp/jsi -I cpp/rnskia -I cpp/utils \
    -I "$SKIA_INCLUDE" -I "$DAWN_INCLUDE" -I "$HERMES/include" \
    -I "$REACT_NATIVE/ReactCommon" -I "$REACT_NATIVE/ReactCommon/callinvoker" \
    "$benchmark" cpp/jsi/JSICache.cpp cpp/api/third_party/CSSColorParser.cpp \
    "$SKIA_INCLUDE/modules/jsonreader/SkJSONReader.cpp" \
    $(ls "$SKIA_LIBS"/*.xcframework/macos-arm64_x86_64/*.a) "$DAWN_LIB" \
    -F "$HERMES/Library/Frameworks/macosx" -framework hermesvm \
    -Wl,-rpath,"$HERMES/Library/Frameworks/macosx" \
    -framework CoreFoundation -framework CoreGraphics -framework CoreText \
    -framework CoreServices -framework Foundation -framework ImageIO \
    -framework IOKit -framework IOSurface -framework Metal \
    -framework QuartzCore -framework Cocoa \
    -Wl,-w \
    -o "$OUT/$name"
  "$OUT/$name" "$@"
done
