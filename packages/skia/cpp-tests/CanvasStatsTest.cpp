// Check the public snapshot in Hermes without needing a window or a GPU.
#include <cstdio>
#include <memory>

#include <hermes/hermes.h>

#include "api/JsiSkCanvasStats.h"

int main() {
  namespace jsi = facebook::jsi;
  auto runtime = facebook::hermes::makeHermesRuntime();
  rnsurface::FrameScheduler::Stats stats;
  RNSkia::RNSkGraphiteTargetInfo target;
  auto sample = [&](const char *name) {
    runtime->global().setProperty(
        *runtime, name,
        RNSkia::canvasStatsToJS(*runtime, 9876500000LL, stats, target));
  };
  sample("empty");
  stats.presents = 4;
  stats.recordings = 5;
  stats.missedDeadlines = 2;
  stats.deferredPresents = 1;
  stats.timeToFirstFrame = 12500000;
  stats.totalRecordingTime = 3450000;
  stats.totalSubmissionTime = 7650000;
  target.width = 300;
  target.height = 200;
  target.pixelDensity = 3;
  target.colorType = kRGBA_8888_SkColorType;
  sample("rgba");
  target.colorType = kBGRA_8888_SkColorType;
  sample("bgra");
  target.colorType = kRGBA_1010102_SkColorType;
  sample("ten");
  target.colorType = kRGBA_F16_SkColorType;
  sample("half");
  auto result =
      runtime->evaluateJavaScript(std::make_shared<jsi::StringBuffer>(R"JS(
    var frames = JSON.parse(JSON.stringify(rgba)).frames;
    empty.surface === null && empty.frames.timeToFirstFrame === null &&
    empty.frames.presented === 0 && rgba.timestamp === 9876.5 &&
    frames.presented === 4 && frames.recordingsCompleted === 5 &&
    frames.missedDeadlines === 2 && frames.deferredPresents === 1 &&
    frames.timeToFirstFrame === 12.5 && frames.totalRecordingTime === 3.45 &&
    frames.totalSubmissionTime === 7.65 &&
    rgba.surface.pixelWidth === 300 && rgba.surface.pixelHeight === 200 &&
    rgba.surface.format === "rgba8unorm" && rgba.surface.bytesPerBuffer === 240000 &&
    bgra.surface.format === "bgra8unorm" && bgra.surface.bytesPerBuffer === 240000 &&
    ten.surface.format === "rgb10a2unorm" && ten.surface.bytesPerBuffer === 240000 &&
    half.surface.format === "rgba16float" && half.surface.bytesPerBuffer === 480000
  )JS"),
                                  "CanvasStatsTest.js");
  if (!result.getBool()) {
    std::fprintf(stderr, "FAIL: unexpected canvas stats\n");
    return 1;
  }
  std::printf("CanvasStatsTest: passed\n");
  return 0;
}
