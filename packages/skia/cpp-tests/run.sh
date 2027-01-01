#!/bin/sh
# Builds and runs the host-side C++ tests against the Skia headers that
# `yarn copy-skia-headers` puts in cpp/skia (SKIA_INCLUDE overrides it) and
# the Dawn headers `yarn copy-skia-headers` puts in cpp/dawn
# (DAWN_INCLUDE overrides it).
#
# The tests that need Skia itself run on a Mac with the binaries the package
# ships for macOS (SKIA_LIBS, DAWN_LIB). The JSI tests use the Hermes that
# CocoaPods installs for the example app (HERMES overrides it: a hermes-engine
# destroot, with include/ and Library/Frameworks/macosx).
set -e
cd "$(dirname "$0")/.."
SKIA_INCLUDE="${SKIA_INCLUDE:-cpp/skia}"
DAWN_INCLUDE="${DAWN_INCLUDE:-cpp/dawn/include}"
CXX="${CXX:-clang++}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
SKIA_LIBS="${SKIA_LIBS:-libs/macos}"
DAWN_LIB="${DAWN_LIB:-libs/dawn/apple/libwebgpu_dawn.xcframework/macos-arm64_x86_64/libwebgpu_dawn.a}"
SKIA_DEFINES="-DSK_GRAPHITE=1 -DSK_RELEASE=1 -DSK_IMAGE_READ_PIXELS_DISABLE_LEGACY_API=1 -DSK_DISABLE_LEGACY_SHAPER_FACTORY=1"
FRAMEWORKS="-framework CoreFoundation -framework CoreGraphics -framework CoreText -framework CoreServices -framework Foundation -framework ImageIO"
HAS_SKIA=""
if [ "$(uname)" = Darwin ] && [ -d "$SKIA_LIBS/libskia.xcframework" ]; then
  HAS_SKIA=1
fi
if [ -z "$HERMES" ]; then
  for pods in ../../apps/example/ios/Pods ../../apps/example-macos/macos/Pods; do
    if [ -d "$pods/hermes-engine/destroot/Library/Frameworks/macosx" ]; then
      HERMES="$(cd "$pods/hermes-engine/destroot" && pwd)"
      break
    fi
  done
fi
for test in cpp-tests/*.cpp; do
  name="$(basename "$test" .cpp)"
  # The sources a test needs beside itself: the shared files are not
  # header-only.
  sources=""
  case "$name" in
    DawnBlobCacheTest) sources="cpp/rnwgpu/DawnBlobCache.cpp" ;;
    DawnEventPumpTest) sources="cpp/rnwgpu/DawnEventPump.cpp" ;;
  esac
  # On a Mac the render thread is a CFRunLoop with autorelease pools.
  libs=""
  if [ "$name" = RenderThreadTest ] && [ "$(uname)" = Darwin ]; then
    libs="-framework CoreFoundation -lobjc"
  fi
  flags=""
  if [ "$name" = RecordingTest ]; then
    # It replays recordings into a canvas, which takes Skia itself: the
    # package ships it built for Apple platforms only. Elsewhere the test is
    # compiled and not linked, which still shows that the recording and its
    # commands build without JSI (nothing on the include path provides it).
    flags="$SKIA_DEFINES"
    if [ -z "$HAS_SKIA" ]; then
      # shellcheck disable=SC2086
      "$CXX" -std=c++20 -fsyntax-only $flags -I "$SKIA_INCLUDE" -I cpp "$test"
      echo "$name: compiled without JSI (not run: no Skia binaries for this host)"
      continue
    fi
    libs="$(ls "$SKIA_LIBS"/*.xcframework/macos-arm64_x86_64/*.a) $FRAMEWORKS -Wl,-w"
    # Once more under the thread sanitizer: reads are published while other
    # threads replay.
    # shellcheck disable=SC2086
    "$CXX" -std=c++20 -g -fsanitize=thread $flags -I "$SKIA_INCLUDE" -I cpp "$test" $libs -o "$OUT/$name-tsan"
    "$OUT/$name-tsan"
  fi
  if [ "$name" = RecorderTest ] || [ "$name" = GpuCapabilitiesTest ] || [ "$name" = CanvasStatsTest ]; then
    if [ -z "$HAS_SKIA" ] || [ -z "$HERMES" ]; then
      echo "$name: skipped, it needs the macOS Skia binaries and Hermes (pod install in apps/example)"
      continue
    fi
    REACT_NATIVE="${REACT_NATIVE:-$(node -p "require('path').dirname(require.resolve('react-native/package.json'))")}"
    flags="$SKIA_DEFINES -I cpp/api -I cpp/jsi -I cpp/rnskia -I cpp/utils -I $HERMES/include -I $REACT_NATIVE/ReactCommon -I $REACT_NATIVE/ReactCommon/callinvoker"
    libs="$DAWN_LIB -F $HERMES/Library/Frameworks/macosx -framework hermesvm -Wl,-rpath,$HERMES/Library/Frameworks/macosx $FRAMEWORKS -framework IOKit -framework IOSurface -framework Metal -framework QuartzCore -framework Cocoa -Wl,-w"
    if [ "$name" = RecorderTest ]; then
      sources="cpp/jsi/JSICache.cpp cpp/api/third_party/CSSColorParser.cpp $SKIA_INCLUDE/modules/jsonreader/SkJSONReader.cpp"
    fi
    if [ "$name" = RecorderTest ] || [ "$name" = CanvasStatsTest ]; then
      libs="$(ls "$SKIA_LIBS"/*.xcframework/macos-arm64_x86_64/*.a) $libs"
    fi
  fi
  # shellcheck disable=SC2086
  "$CXX" -std=c++20 $flags -I "$SKIA_INCLUDE" -I "$DAWN_INCLUDE" -I cpp -I android/cpp "$test" $sources $libs -o "$OUT/$name"
  "$OUT/$name"
done
