// Host-side test of the recording (cpp/api/recorder/RNRecording.h) and of its
// commands, without a JS runtime: the commands are recorded through a reader
// of this file, where the app records them from JS props (JsiPropsReader), and
// replayed into a raster canvas.
//
// Nothing on the include path provides JSI (see run.sh), so compiling this
// file is itself the check that the recording and the commands do not depend
// on it. Running it takes Skia, which run.sh links on a Mac.

#include <any>
#include <atomic>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "api/recorder/ColorFilters.h"
#include "api/recorder/Drawings.h"
#include "api/recorder/ImageFilters.h"
#include "api/recorder/Paint.h"
#include "api/recorder/PathEffects.h"
#include "api/recorder/RNRecording.h"
#include "api/recorder/Shaders.h"

#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include "include/utils/SkNoDrawCanvas.h"

namespace {

using namespace RNSkia; // NOLINT

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

/** Marks a property as driven by a value of the block. */
struct Animated {};

/**
 * The props of a node, by name: what a command reads its properties from. A
 * value must have the exact type of the property it is for.
 */
class Props {
public:
  explicit Props(ValueBlock &layout) : _layout(layout) {}

  template <typename T> Props &set(const char *name, T value) {
    _values[name] = std::move(value);
    return *this;
  }

  Props &animate(const char *name) { return set(name, Animated{}); }

  template <typename T> void operator()(const char *name, Prop<T> &prop) {
    auto it = _values.find(name);
    if (it == _values.end()) {
      return;
    }
    if (it->second.type() == typeid(Animated)) {
      if (version < 0) {
        version = _layout.allocate<uint64_t>(0);
      }
      _cells[name] = prop.animate(_layout);
    } else {
      prop = std::any_cast<T>(it->second);
    }
  }

  /** The cell of an animated property. */
  int32_t cell(const char *name) const { return _cells.at(name); }

  /** The version cell of the command that read the props. */
  int32_t version = -1;

private:
  ValueBlock &_layout;
  std::map<std::string, std::any> _values;
  std::map<std::string, int32_t> _cells;
};

/** A recording recorded from here: what Recorder does from JS props. */
class TestRecording : public Recording {
public:
  using Recording::layout;

  Props props() { return Props(layout); }

  template <typename Cmd, typename... Args>
  void add(Props &props, Args &&...args) {
    auto command = std::make_unique<Cmd>(props, std::forward<Args>(args)...);
    command->versionCell = props.version;
    pushCommand(std::move(command));
  }

  void add(CommandType type) { pushCommand(std::make_unique<Command>(type)); }

  void openGroup(Props &props) {
    auto group = std::make_unique<GroupCommand>();
    group->read(props);
    pushGroup(std::move(group));
  }

  void openGroup() { pushGroup(std::make_unique<GroupCommand>()); }

  void closeGroup() { popGroup(); }

  /** A rectangle of a color, as the visitor records a <Rect>. */
  void addRect(Props &paint, Props &rect) {
    add<SavePaintCmd>(paint, false);
    add(CommandType::MaterializePaint);
    add<RectCmd>(rect);
    add(CommandType::RestorePaint);
  }

  /**
   * A read of the shared values: `write` fills the block, and tells for each
   * command it changed a property of.
   */
  template <typename Write> void read(Write &&write) {
    auto next = beginRead();
    write(*next, [&](const Props &props) {
      next->write(props.version, nextVersion());
    });
    endRead(std::move(next), std::nullopt, true);
  }
};

Props color(TestRecording &recording, SkColor value) {
  auto props = recording.props();
  props.set("color", std::optional<SkColor>(value));
  return props;
}

Props rect(TestRecording &recording, float x, float y, float size) {
  auto props = recording.props();
  props.set("x", x).set("y", y);
  props.set("width", std::optional<float>(size));
  props.set("height", std::optional<float>(size));
  return props;
}

/** Replays into 40 by 40 pixels, cleared to white. */
class Raster {
public:
  void draw(const Recording &recording) {
    auto *canvas = _surface->getCanvas();
    canvas->clear(SK_ColorWHITE);
    DrawingCtx ctx(canvas);
    recording.play(&ctx);
  }

  SkColor at(int x, int y) {
    SkPixmap pixmap;
    _surface->peekPixels(&pixmap);
    return pixmap.getColor(x, y);
  }

private:
  sk_sp<SkSurface> _surface =
      SkSurfaces::Raster(SkImageInfo::MakeN32Premul(40, 40));
};

/** Keeps the last rectangle drawn and the shader it was drawn with. */
class Probe : public SkNoDrawCanvas {
public:
  Probe() : SkNoDrawCanvas(100, 100) {}

  SkRect rect = SkRect::MakeEmpty();
  sk_sp<SkShader> shader;

  void draw(const Recording &recording) {
    DrawingCtx ctx(this);
    recording.play(&ctx);
  }

protected:
  void onDrawRect(const SkRect &drawn, const SkPaint &paint) override {
    rect = drawn;
    shader = paint.refShader();
  }
};

void testStaticScene() {
  TestRecording recording;
  auto paint = color(recording, SK_ColorRED);
  auto shape = rect(recording, 0, 0, 10);
  recording.addRect(paint, shape);

  expect(!recording.isAnimated(), "a scene without shared values is static");
  expect(recording.isReady(), "a static scene is ready as recorded");
  Raster raster;
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorRED, "the rectangle is drawn");
  expect(raster.at(20, 20) == SK_ColorWHITE, "nothing is drawn beside it");
}

void testAnimatedValues() {
  TestRecording recording;
  auto paint = recording.props();
  paint.animate("color");
  auto shape = rect(recording, 0, 0, 10);
  shape.animate("x");
  recording.addRect(paint, shape);

  expect(recording.isAnimated(), "a scene with shared values is animated");
  expect(!recording.isReady(), "no frame before the first read");

  recording.read([&](ValueBlock &values, auto changed) {
    values.write(paint.cell("color"), std::optional<SkColor>(SK_ColorRED));
    values.write(shape.cell("x"), 0.0f);
    changed(paint);
    changed(shape);
  });
  expect(recording.isReady(), "ready once every value was read");
  Raster raster;
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorRED, "the first read is drawn");

  recording.read([&](ValueBlock &values, auto changed) {
    values.write(paint.cell("color"), std::optional<SkColor>(SK_ColorBLUE));
    values.write(shape.cell("x"), 20.0f);
    changed(paint);
    changed(shape);
  });
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorWHITE, "the rectangle moved");
  expect(raster.at(25, 5) == SK_ColorBLUE, "the second read is drawn");
}

void testObjectSlot() {
  TestRecording recording;
  auto paint = color(recording, SK_ColorRED);
  auto shape = recording.props();
  shape.animate("path").set("start", 0.0f).set("end", 1.0f);
  recording.add<SavePaintCmd>(paint, false);
  recording.add(CommandType::MaterializePaint);
  recording.add<PathCmd>(shape);
  recording.add(CommandType::RestorePaint);

  Raster raster;
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorWHITE, "an unbound slot draws nothing");

  recording.read([&](ValueBlock &values, auto changed) {
    values.bind(shape.cell("path"), std::make_shared<const SkPath>(
                                        SkPath::Rect(SkRect::MakeWH(10, 10))));
    changed(shape);
  });
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorRED, "the bound path is drawn");
}

// A red square with a <RuntimeShader> that moves what it filters by 20 to the
// right, next to an <Offset y={20} />.
void testRuntimeShaderImageFilter() {
  const auto shift = SkRuntimeEffect::MakeForShader(
      SkString("uniform shader image; half4 main(float2 p) {"
               "  return image.eval(p - float2(20, 0)); }"));
  expect(shift.effect != nullptr, "the shader compiles");

  const auto draw = [&](auto &&declareFilters) {
    TestRecording recording;
    auto paint = color(recording, SK_ColorRED);
    auto shape = rect(recording, 0, 0, 10);
    auto offset = recording.props();
    offset.set("x", 0.0f).set("y", 20.0f);
    auto runtimeShader = recording.props();
    runtimeShader.set("source", shift.effect);
    recording.add<SavePaintCmd>(paint, false);
    recording.add<OffsetImageFilterCmd>(offset);
    recording.add<RuntimeShaderImageFilterCmd>(runtimeShader);
    declareFilters(recording);
    recording.add(CommandType::MaterializePaint);
    recording.add<RectCmd>(shape);
    recording.add(CommandType::RestorePaint);
    Raster raster;
    raster.draw(recording);
    return raster;
  };

  // The offset is the child of the runtime shader.
  auto child = draw([](TestRecording &recording) {
    recording.add(CommandType::ComposeImageFilter);
  });
  expect(child.at(25, 25) == SK_ColorRED,
         "a runtime shader filters the result of its child");

  // Both are the children of a <Blend>.
  auto blended = draw([](TestRecording &recording) {
    auto blend = recording.props();
    blend.set("mode", SkBlendMode::kSrcOver);
    recording.add<BlendImageFilterCmd>(blend, 2);
  });
  expect(blended.at(5, 25) == SK_ColorRED && blended.at(25, 5) == SK_ColorRED,
         "a blend draws the two filters");
  expect(blended.at(25, 25) == SK_ColorWHITE,
         "a runtime shader leaves the filter declared before it alone");
}

// Two rectangles on top of each other, each in a group: `first` is recorded
// first and `second` last, so that `second` covers `first` unless a z-index
// says otherwise.
void addStack(TestRecording &recording, Props &first, Props &second) {
  recording.openGroup();
  auto red = color(recording, SK_ColorRED);
  auto blue = color(recording, SK_ColorBLUE);
  auto shape = rect(recording, 0, 0, 10);
  recording.openGroup(first);
  recording.addRect(red, shape);
  recording.closeGroup();
  recording.openGroup(second);
  recording.addRect(blue, shape);
  recording.closeGroup();
  recording.closeGroup();
}

void testZIndex() {
  Raster raster;
  {
    TestRecording recording;
    auto first = recording.props();
    auto second = recording.props();
    addStack(recording, first, second);
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorBLUE, "groups draw in recording order");
  }
  {
    TestRecording recording;
    auto first = recording.props();
    first.set("zIndex", std::optional<float>(2.0f));
    auto second = recording.props();
    second.set("zIndex", std::optional<float>(1.0f));
    addStack(recording, first, second);
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorRED, "a static z-index orders groups");
  }
  {
    TestRecording recording;
    auto first = recording.props();
    first.set("zIndex", std::optional<float>(1.0f));
    auto second = recording.props();
    second.animate("zIndex");
    addStack(recording, first, second);
    recording.read([&](ValueBlock &values, auto) {
      values.write(second.cell("zIndex"), std::optional<float>(0.0f));
    });
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorRED, "an animated z-index below");
    recording.read([&](ValueBlock &values, auto) {
      values.write(second.cell("zIndex"), std::optional<float>(3.0f));
    });
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorBLUE, "an animated z-index above");
  }
}

// A red square with the filters <Offset x={20} /> and <Blend mode="srcOver">
// <Offset /><Offset y={20} /></Blend>: the blend draws the square twice, one
// above the other, and the offset moves the two.
void testBlendAfterAnImageFilter() {
  TestRecording recording;
  auto paint = color(recording, SK_ColorRED);
  auto shape = rect(recording, 0, 0, 10);
  recording.add<SavePaintCmd>(paint, false);
  for (const auto &by :
       {SkPoint::Make(20, 0), SkPoint::Make(0, 0), SkPoint::Make(0, 20)}) {
    auto offset = recording.props();
    offset.set("x", by.x()).set("y", by.y());
    recording.add<OffsetImageFilterCmd>(offset);
  }
  auto blend = recording.props();
  blend.set("mode", SkBlendMode::kSrcOver);
  recording.add<BlendImageFilterCmd>(blend, 2);
  recording.add(CommandType::MaterializePaint);
  recording.add<RectCmd>(shape);
  recording.add(CommandType::RestorePaint);

  Raster raster;
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorWHITE && raster.at(5, 25) == SK_ColorWHITE,
         "a filter declared before a blend is not one of its inputs");
  expect(raster.at(25, 5) == SK_ColorRED && raster.at(25, 25) == SK_ColorRED,
         "it applies to the result of the blend");
}

void testDerivedObjects() {
  TestRecording recording;
  auto paint = recording.props();
  auto gradient = recording.props();
  gradient.set("start", SkPoint::Make(0, 0)).animate("end");
  gradient.set("colors", std::vector<SkColor>{SK_ColorRED, SK_ColorBLUE});
  auto shape = rect(recording, 0, 0, 10);
  recording.add<SavePaintCmd>(paint, false);
  recording.add<LinearGradientCmd>(gradient);
  recording.add(CommandType::MaterializePaint);
  recording.add<RectCmd>(shape);
  recording.add(CommandType::RestorePaint);

  recording.read([&](ValueBlock &values, auto changed) {
    values.write(gradient.cell("end"), SkPoint::Make(10, 0));
    changed(gradient);
  });
  Probe probe;
  probe.draw(recording);
  auto first = probe.shader;
  expect(first != nullptr, "the gradient is the shader of the paint");
  probe.draw(recording);
  expect(probe.shader == first, "a replay reuses the gradient");

  // A read that changes nothing: the same values, the same version.
  recording.read([&](ValueBlock &values, auto) {
    values.write(gradient.cell("end"), SkPoint::Make(10, 0));
  });
  probe.draw(recording);
  expect(probe.shader == first, "an unchanged value keeps the gradient");

  recording.read([&](ValueBlock &values, auto changed) {
    values.write(gradient.cell("end"), SkPoint::Make(5, 0));
    changed(gradient);
  });
  probe.draw(recording);
  expect(probe.shader != first, "a changed value rebuilds the gradient");

  Raster raster;
  raster.draw(recording);
  expect(SkColorGetR(raster.at(0, 5)) > SkColorGetR(raster.at(9, 5)),
         "the gradient is drawn");
}

// Reads published from one thread while two others replay: a replay draws
// with one read, whole (the rectangle is as wide as it is far from the
// origin in every read), and nothing races (run.sh runs this under the
// thread sanitizer).
void testConcurrentReplays() {
  TestRecording recording;
  auto paint = color(recording, SK_ColorRED);
  auto shape = recording.props();
  shape.animate("x").animate("width");
  shape.set("height", std::optional<float>(10.0f));
  auto gradient = recording.props();
  gradient.set("start", SkPoint::Make(0, 0)).animate("end");
  gradient.set("colors", std::vector<SkColor>{SK_ColorRED, SK_ColorBLUE});
  recording.add<SavePaintCmd>(paint, false);
  recording.add<LinearGradientCmd>(gradient);
  recording.add(CommandType::MaterializePaint);
  recording.add<RectCmd>(shape);
  recording.add(CommandType::RestorePaint);

  const auto publish = [&](float x) {
    recording.read([&](ValueBlock &values, auto changed) {
      values.write(shape.cell("x"), x);
      values.write(shape.cell("width"), std::optional<float>(x));
      values.write(gradient.cell("end"), SkPoint::Make(x, 0));
      changed(shape);
      changed(gradient);
    });
  };
  publish(1);

  std::atomic<bool> done{false};
  std::atomic<int> torn{0};
  std::atomic<int> replays{0};
  const auto replay = [&]() {
    Probe probe;
    while (!done.load()) {
      probe.draw(recording);
      if (probe.rect.x() != probe.rect.width() || probe.shader == nullptr) {
        torn++;
      }
      replays++;
    }
  };
  std::thread renderThread(replay);
  std::thread snapshotThread(replay);
  for (int i = 1; i <= 20000; i++) {
    publish(static_cast<float>(i % 90 + 1));
  }
  done = true;
  renderThread.join();
  snapshotThread.join();
  expect(replays.load() > 0, "the replays ran");
  expect(torn.load() == 0, "a replay never sees half of a read");
}

} // namespace

int main() {
  testStaticScene();
  testAnimatedValues();
  testObjectSlot();
  testRuntimeShaderImageFilter();
  testZIndex();
  testBlendAfterAnImageFilter();
  testDerivedObjects();
  testConcurrentReplays();
  if (failures > 0) {
    return 1;
  }
  std::printf("RecordingTest: all checks passed\n");
  return 0;
}
