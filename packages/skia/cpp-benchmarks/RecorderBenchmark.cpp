// Host-side benchmark of the scene recorder (cpp/api/recorder), built against
// the macOS Skia binaries and Hermes (see run.sh). It records a scene through
// the same JSI calls the scene graph visitor makes (src/sksg/Recorder/
// Visitor.ts), then measures, per animated frame:
//
//   update: readUpdates(), what the Reanimated mapper runs on the UI
//           thread when a shared value changes;
//   replay: Recording::play(), what the render thread runs for each frame, into
//           a canvas that draws nothing, so that the time is the recorder's
//           own and not the rasterizer's;
//   allocations: the heap allocations of each, counted through libmalloc's
//           logger hook (every malloc of the process: the recorder's, Skia's
//           and the JS engine's).
//
// A second table replays scenes where a single prop animates among a growing
// number of nodes, without and with static gradients and blurs on them: the
// difference is the cost of the static work a replay redoes.
//
// Each scene also prints a checksum of the pixels of a few of its frames,
// rasterized: two versions of the recorder that draw the same thing print the
// same checksums.
//
// Usage: RecorderBenchmark [--nodes N] [--animated N] [--frames N]

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <hermes/hermes.h>
#include <jsi/jsi.h>

#include "api/recorder/JSIRecorder.h"

#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include "include/utils/SkNoDrawCanvas.h"

namespace jsi = facebook::jsi;

// libmalloc calls this hook, when set, on every allocation and deallocation
// (it is what MallocStackLogging installs).
extern "C" {
typedef void(malloc_logger_t)(uint32_t type, uintptr_t arg1, uintptr_t arg2,
                              uintptr_t arg3, uintptr_t result,
                              uint32_t num_hot_frames_to_skip);
extern malloc_logger_t *malloc_logger;
}

// JSICanvasStore::present() needs it; nothing is presented here.
void RNSkia::presentRecording(size_t, std::shared_ptr<const Recording>) {}

namespace {

uint64_t gAllocations = 0;

void countAllocation(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                     uint32_t) {
  // MALLOC_LOG_TYPE_ALLOCATE: malloc, calloc and realloc.
  if ((type & 2) != 0) {
    gAllocations++;
  }
}

using Clock = std::chrono::steady_clock;

struct Measure {
  std::vector<double> micros;
  uint64_t allocations = 0;

  template <typename F> void run(F &&f) {
    const auto allocationsBefore = gAllocations;
    malloc_logger = &countAllocation;
    const auto start = Clock::now();
    f();
    const auto end = Clock::now();
    malloc_logger = nullptr;
    allocations += gAllocations - allocationsBefore;
    micros.push_back(
        std::chrono::duration<double, std::micro>(end - start).count());
  }

  double percentile(double p) const {
    auto sorted = micros;
    std::sort(sorted.begin(), sorted.end());
    return sorted[static_cast<size_t>(p * (sorted.size() - 1))];
  }

  double allocationsPerRun() const {
    return static_cast<double>(allocations) / micros.size();
  }
};

// Records `nodes` nodes the way the visitor does: a group with a transform
// around a shape with its paint. `animated` of them have one prop driven by a
// shared value, in turn a transform, a color, a size and an opacity. With
// `effects` set to 1, one shape in four has a static linear gradient (the
// animated scene); to 2, every shape has one, and one in four a static blur;
// to 0, none has any.
// Returns the shared values in slot order and the function that moves them
// to a frame.
const char *kScene = R"JS(
(function (recorder, nodes, animated, effects) {
  var updates = [];
  var sv = function (update) {
    var s = { _isReanimatedSharedValue: true, value: update(0) };
    updates.push(function (t) {
      s.value = update(t);
    });
    return s;
  };
  var gradient = {
    start: { x: 0, y: 0 },
    end: { x: 8, y: 8 },
    colors: ["#61dafb", "#fb61da", "#dafb61"],
  };
  var blur = { blur: 2, mode: "decal" };
  var count = 0;
  var node = function (i) {
    var x = (i % 40) * 10;
    var y = Math.floor(i / 40) * 10;
    var kind = -1;
    if (
      count < animated &&
      Math.floor(((i + 1) * animated) / nodes) >
        Math.floor((i * animated) / nodes)
    ) {
      kind = count % 4;
      count++;
    }
    // <Group transform>
    var transform = [{ translateX: x }, { translateY: y }];
    if (kind === 0) {
      transform = sv(function (t) {
        return [{ translateX: x + (t % 10) }, { translateY: y }, { rotate: t / 100 }];
      });
    }
    recorder.beginList();
    recorder.saveCTM({ transform: transform });
    // The shape, with its paint props among its own.
    var shape = i % 4;
    var props = { color: "#3498db" };
    if (kind === 1) {
      props.color = sv(function (t) {
        return "rgba(" + (t % 255) + ", 100, 50, 1)";
      });
    }
    if (kind === 3) {
      props.opacity = sv(function (t) {
        return (t % 100) / 100;
      });
    }
    var size = 8;
    if (kind === 2) {
      size = sv(function (t) {
        return 4 + (t % 5);
      });
    }
    var hasGradient = effects === 2 || (effects === 1 && shape === 2);
    var hasBlur = effects === 2 && i % 4 === 0;
    var paint = {};
    if (props.color !== undefined) {
      paint.color = props.color;
    }
    if (props.opacity !== undefined) {
      paint.opacity = props.opacity;
    }
    if (shape === 3) {
      props.style = paint.style = "stroke";
      props.strokeWidth = paint.strokeWidth = 1;
    }
    recorder.beginList();
    recorder.savePaint(paint, false);
    if (hasBlur) {
      recorder.pushImageFilter("skBlurImageFilter", blur);
    }
    if (hasGradient) {
      recorder.pushShader("skLinearGradient", gradient, 0);
    }
    recorder.materializePaint();
    if (shape === 0) {
      props.cx = 4;
      props.cy = 4;
      props.r = kind === 2 ? size : 4;
      recorder.drawCircle(props);
    } else if (shape === 1) {
      props.x = 0;
      props.y = 0;
      props.width = size;
      props.height = 8;
      recorder.drawRect(props);
    } else if (shape === 2) {
      props.x = 0;
      props.y = 0;
      props.width = size;
      props.height = 8;
      props.r = 2;
      recorder.drawRRect(props);
    } else {
      props.path = "M 0 0 L 8 8 L 0 8 Z";
      props.start = 0;
      props.end = 1;
      recorder.drawPath(props);
    }
    recorder.restorePaint();
    recorder.endList();
    recorder.restoreCTM();
    recorder.endList();
  };
  for (var i = 0; i < nodes; i++) {
    node(i);
  }
  return {
    update: function (t) {
      for (var j = 0; j < updates.length; j++) {
        updates[j](t);
      }
    },
  };
})
)JS";

struct Scene {
  std::shared_ptr<RNSkia::Recording> recording;
  jsi::Array values;
  jsi::Function update;
  double recordMicros;
  double reader;
};

Scene record(jsi::Runtime &runtime, const jsi::Function &builder, int nodes,
             int animated, int effects) {
  auto wrapper = std::make_shared<RNSkia::JSIRecorder>(nullptr);
  auto object = RNSkia::makeJsiObject(runtime, wrapper);
  const auto start = Clock::now();
  auto scene =
      builder.call(runtime, object, nodes, animated, effects).asObject(runtime);
  auto [recording, sharedValues] = wrapper->getObject()->finish();
  auto values = sharedValues.take(runtime, recording->valueIDs(), nullptr);
  const auto end = Clock::now();
  const auto reader = recording->store()->openReader(recording->valueIDs());
  return {std::move(recording), std::move(values),
          scene.getPropertyAsFunction(runtime, "update"),
          std::chrono::duration<double, std::micro>(end - start).count(),
          reader};
}

struct Result {
  Measure update;
  Measure replay;
};

Result animate(jsi::Runtime &runtime, Scene &scene, int frames) {
  Result result;
  SkNoDrawCanvas canvas(2000, 2000);
  const int warmup = std::max(10, frames / 10);
  for (int frame = 0; frame < warmup + frames; frame++) {
    scene.update.call(runtime, frame);
    Measure discarded;
    auto &update = frame < warmup ? discarded : result.update;
    auto &replay = frame < warmup ? discarded : result.replay;
    update.run([&] {
      if (auto error = RNSkia::readUpdates(runtime, scene.recording->store(),
                                           scene.reader, scene.values)
                           .error) {
        std::fprintf(stderr, "readUpdates: %s\n", error->c_str());
        std::exit(1);
      }
    });
    if (!scene.recording->isReady()) {
      std::fprintf(stderr, "The recording is not ready after an update\n");
      std::exit(1);
    }
    replay.run([&] {
      RNSkia::DrawingCtx ctx(&canvas);
      scene.recording->play(&ctx);
    });
  }
  return result;
}

uint64_t checksum(jsi::Runtime &runtime, Scene &scene) {
  auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(400, 250));
  uint64_t hash = 1469598103934665603ull;
  for (int frame : {0, 7, 50}) {
    scene.update.call(runtime, frame);
    RNSkia::readUpdates(runtime, scene.recording->store(), scene.reader,
                        scene.values);
    auto *canvas = surface->getCanvas();
    canvas->clear(SK_ColorWHITE);
    RNSkia::DrawingCtx ctx(canvas);
    scene.recording->play(&ctx);
    SkPixmap pixmap;
    surface->peekPixels(&pixmap);
    const auto *bytes = static_cast<const uint8_t *>(pixmap.addr());
    for (size_t i = 0; i < pixmap.computeByteSize(); i++) {
      hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
  }
  return hash;
}

int argument(int argc, char **argv, const char *name, int fallback) {
  for (int i = 1; i + 1 < argc; i++) {
    if (std::strcmp(argv[i], name) == 0) {
      return std::atoi(argv[i + 1]);
    }
  }
  return fallback;
}

} // namespace

int main(int argc, char **argv) {
  const int nodes = argument(argc, argv, "--nodes", 1000);
  const int animated = argument(argc, argv, "--animated", 100);
  const int frames = argument(argc, argv, "--frames", 500);

  auto hermes = facebook::hermes::makeHermesRuntime();
  jsi::Runtime &runtime = *hermes;
  auto builder =
      runtime
          .evaluateJavaScript(std::make_shared<jsi::StringBuffer>(kScene),
                              "scene.js")
          .asObject(runtime)
          .asFunction(runtime);

  {
    auto scene = record(runtime, builder, nodes, animated, 1);
    auto result = animate(runtime, scene, frames);
    std::printf("Animated scene: %d nodes, %d animated props, %d frames\n",
                nodes, animated, frames);
    std::printf("  record  %9.1f us\n", scene.recordMicros);
    std::printf("  update  %9.1f us median  %9.1f us p95  %8.1f allocations "
                "per frame\n",
                result.update.percentile(0.5), result.update.percentile(0.95),
                result.update.allocationsPerRun());
    std::printf("  replay  %9.1f us median  %9.1f us p95  %8.1f allocations "
                "per frame\n",
                result.replay.percentile(0.5), result.replay.percentile(0.95),
                result.replay.allocationsPerRun());
    std::printf("  checksum %016llx\n",
                static_cast<unsigned long long>(checksum(runtime, scene)));
  }

  std::printf("\nStatic work: 1 animated prop among N nodes, without and "
              "with a static gradient on each (and a static blur on one in "
              "four)\n");
  for (int count : {250, 500, 1000, 2000}) {
    auto plain = record(runtime, builder, count, 1, 0);
    auto effects = record(runtime, builder, count, 1, 2);
    const auto runs = std::max(50, frames / 5);
    auto plainResult = animate(runtime, plain, runs);
    auto effectsResult = animate(runtime, effects, runs);
    std::printf("  N = %4d  replay  %7.1f us without  %7.1f us with  "
                "(%.1f and %.1f allocations per frame)  checksum %016llx\n",
                count, plainResult.replay.percentile(0.5),
                effectsResult.replay.percentile(0.5),
                plainResult.replay.allocationsPerRun(),
                effectsResult.replay.allocationsPerRun(),
                static_cast<unsigned long long>(checksum(runtime, effects)));
  }
  return 0;
}
