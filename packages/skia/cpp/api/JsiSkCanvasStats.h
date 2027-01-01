#pragma once

#include <jsi/jsi.h>
#include <utility>

#include "include/core/SkImageInfo.h"
#include "rnskia/RNSkGraphiteTargetInfo.h"
#include "rnsurface/FrameScheduler.h"

namespace RNSkia {

namespace jsi = facebook::jsi;

// Use the format the window granted. A high bit depth request may fall
// back to 8 bits, and even when granted it still takes 4 bytes on Android.
inline jsi::Value canvasSurfaceToJS(jsi::Runtime &runtime,
                                    const RNSkGraphiteTargetInfo &target) {
  if (target.width <= 0 || target.height <= 0) {
    return jsi::Value::null();
  }
  const char *format;
  switch (target.colorType) {
  case kRGBA_8888_SkColorType:
    format = "rgba8unorm";
    break;
  case kBGRA_8888_SkColorType:
    format = "bgra8unorm";
    break;
  case kRGBA_1010102_SkColorType:
    format = "rgb10a2unorm";
    break;
  case kRGBA_F16_SkColorType:
    format = "rgba16float";
    break;
  default:
    return jsi::Value::null();
  }
  const double bytes = static_cast<double>(target.width) * target.height *
                       SkColorTypeBytesPerPixel(target.colorType);
  jsi::Object surface(runtime);
  surface.setProperty(runtime, "pixelWidth", target.width);
  surface.setProperty(runtime, "pixelHeight", target.height);
  surface.setProperty(runtime, "format",
                      jsi::String::createFromAscii(runtime, format));
  surface.setProperty(runtime, "bytesPerBuffer", bytes);
  return surface;
}

inline jsi::Object
canvasStatsToJS(jsi::Runtime &runtime, rnsurface::FrameScheduler::Nanos now,
                const rnsurface::FrameScheduler::Stats &stats,
                const RNSkGraphiteTargetInfo &target) {
  auto ms = [](rnsurface::FrameScheduler::Nanos ns) { return ns / 1.0e6; };
  jsi::Object frames(runtime);
  frames.setProperty(runtime, "timeToFirstFrame",
                     stats.presents ? jsi::Value(ms(stats.timeToFirstFrame))
                                    : jsi::Value::null());
  frames.setProperty(runtime, "presented", static_cast<double>(stats.presents));
  frames.setProperty(runtime, "recordingsCompleted",
                     static_cast<double>(stats.recordings));
  frames.setProperty(runtime, "missedDeadlines",
                     static_cast<double>(stats.missedDeadlines));
  frames.setProperty(runtime, "deferredPresents",
                     static_cast<double>(stats.deferredPresents));
  frames.setProperty(runtime, "totalRecordingTime",
                     ms(stats.totalRecordingTime));
  frames.setProperty(runtime, "totalSubmissionTime",
                     ms(stats.totalSubmissionTime));
  jsi::Object result(runtime);
  result.setProperty(runtime, "timestamp", ms(now));
  result.setProperty(runtime, "frames", std::move(frames));
  result.setProperty(runtime, "surface", canvasSurfaceToJS(runtime, target));
  return result;
}

} // namespace RNSkia
