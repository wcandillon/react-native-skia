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
#include <mutex>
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
#include "api/recorder/RNRecordingBuilder.h"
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

/** Marks a property as driven by a value of the store. */
struct Animated {};

/** Identifies a type to the store, as the converter of the type does. */
template <typename T> void typeTag() {}

class TestRecording;

/**
 * The props of a node, by name: what a command reads its properties from. A
 * value must have the exact type of the property it is for.
 */
class Props {
public:
  explicit Props(TestRecording &recording) : _recording(recording) {}

  template <typename T> Props &set(const char *name, T value) {
    _values[name] = std::move(value);
    return *this;
  }

  /** Drives the property with a value of its own, or with this one. */
  Props &animate(const char *name,
                 ValueStore::ValueID id = ValueStore::nextValueID()) {
    ids[name] = id;
    return set(name, Animated{});
  }

  template <typename T> void operator()(const char *name, Prop<T> &prop);

  std::map<std::string, ValueStore::ValueID> ids;
  std::vector<int32_t> versions;

private:
  TestRecording &_recording;
  std::map<std::string, std::any> _values;
};

/** Writes values during a read of a store. */
class Writer {
public:
  explicit Writer(ValueStore::Read &read, std::vector<ValueStore::ValueID> ids)
      : _read(read), _ids(std::move(ids)) {}

  template <typename T>
  void operator()(ValueStore::ValueID id, const T &value) {
    each(id, [&](auto &entry) {
      const auto cell = entry.cell->cell;
      if constexpr (Prop<T>::kNumeric) {
        const bool changed = !_read.isWritten(entry) ||
                             !(_read.block().template read<T>(cell) == value);
        _read.block().write(cell, value);
        _read.onRead(entry, changed);
      } else {
        _read.block().template bind<T>(cell, std::make_shared<const T>(value));
        _read.onRead(entry, true);
      }
    });
  }

  void fail(ValueStore::ValueID id) {
    each(id, [&](auto &entry) { _read.onFailed(entry, "bad value"); });
  }

private:
  template <typename F> void each(ValueStore::ValueID id, F &&f) {
    for (size_t i = 0; i < _ids.size(); i++) {
      if (_ids[i] == id) {
        for (auto &entry : _read.entries(i)) {
          f(entry);
        }
      }
    }
  }

  ValueStore::Read &_read;
  std::vector<ValueStore::ValueID> _ids;
};

/** A read of these values: `write` is given a Writer. */
template <typename Write>
std::optional<std::string> readValues(const std::shared_ptr<ValueStore> &store,
                                      std::vector<ValueStore::ValueID> ids,
                                      Write &&write) {
  ValueStore::Read read(store, ids);
  Writer writer(read, ids);
  write(writer);
  return read.publish();
}

/**
 * A recording recorded from here: what Recorder does from JS props. It is
 * finished as it is first used as a Recording.
 */
class TestRecording : public RecordingBuilder {
public:
  using RecordingBuilder::RecordingBuilder;

  const Recording &finished() {
    if (_finished == nullptr) {
      _finished = finish();
    }
    return *_finished;
  }
  operator const Recording &() { return finished(); }
  bool isAnimated() { return finished().isAnimated(); }
  bool isReady() { return finished().isReady(); }
  const std::shared_ptr<ValueStore> &store() { return finished().store(); }

  Props props() { return Props(*this); }

  template <typename Cmd, typename... Args>
  void add(Props &props, Args &&...args) {
    auto command = std::make_unique<Cmd>(props, std::forward<Args>(args)...);
    command->versionCells = std::exchange(props.versions, {});
    pushCommand(std::move(command));
  }

  void add(CommandType type) { pushCommand(std::make_unique<Command>(type)); }

  void openGroup(Props &props) {
    auto &group = pushGroup();
    group.read(props);
  }

  void openGroup() { pushGroup(); }

  void closeGroup() { popGroup(); }

  /** A rectangle of a color, as the visitor records a <Rect>. */
  void addRect(Props &paint, Props &rect) {
    add<SavePaintCmd>(paint, false);
    add(CommandType::MaterializePaint);
    add<RectCmd>(rect);
    add(CommandType::RestorePaint);
  }

  /** A read of every value of the recording. */
  template <typename Write> void read(Write &&write) {
    readValues(store(), ids, std::forward<Write>(write));
  }

  std::vector<ValueStore::ValueID> ids;

private:
  std::shared_ptr<Recording> _finished;
};

template <typename T> void Props::operator()(const char *name, Prop<T> &prop) {
  auto it = _values.find(name);
  if (it == _values.end()) {
    return;
  }
  if (it->second.type() == typeid(Animated)) {
    const auto id = ids.at(name);
    versions.push_back(_recording.animate(prop, id, &typeTag<T>).version);
    _recording.ids.push_back(id);
  } else {
    prop = std::any_cast<T>(it->second);
  }
}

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

  recording.read([&](Writer &write) {
    write(paint.ids["color"], std::optional<SkColor>(SK_ColorRED));
    write(shape.ids["x"], 0.0f);
  });
  expect(recording.isReady(), "ready once every value was read");
  Raster raster;
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorRED, "the first read is drawn");

  recording.read([&](Writer &write) {
    write(paint.ids["color"], std::optional<SkColor>(SK_ColorBLUE));
    write(shape.ids["x"], 20.0f);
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

  recording.read([&](Writer &write) {
    write(shape.ids["path"], SkPath::Rect(SkRect::MakeWH(10, 10)));
  });
  raster.draw(recording);
  expect(raster.at(5, 5) == SK_ColorRED, "the bound path is drawn");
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
    recording.read([&](Writer &write) {
      write(second.ids["zIndex"], std::optional<float>(0.0f));
    });
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorRED, "an animated z-index below");
    recording.read([&](Writer &write) {
      write(second.ids["zIndex"], std::optional<float>(3.0f));
    });
    raster.draw(recording);
    expect(raster.at(5, 5) == SK_ColorBLUE, "an animated z-index above");
  }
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

  recording.read(
      [&](Writer &write) { write(gradient.ids["end"], SkPoint::Make(10, 0)); });
  Probe probe;
  probe.draw(recording);
  auto first = probe.shader;
  expect(first != nullptr, "the gradient is the shader of the paint");
  probe.draw(recording);
  expect(probe.shader == first, "a replay reuses the gradient");

  // A read that changes nothing: the same values, the same version.
  recording.read(
      [&](Writer &write) { write(gradient.ids["end"], SkPoint::Make(10, 0)); });
  probe.draw(recording);
  expect(probe.shader == first, "an unchanged value keeps the gradient");

  recording.read(
      [&](Writer &write) { write(gradient.ids["end"], SkPoint::Make(5, 0)); });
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
    recording.read([&](Writer &write) {
      write(shape.ids["x"], x);
      write(shape.ids["width"], std::optional<float>(x));
      write(gradient.ids["end"], SkPoint::Make(x, 0));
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

// Reads that overlap: a snapshot on the JS thread, the mapper on the UI one.
void testOverlappingReads() {
  TestRecording recording;
  auto paint = color(recording, SK_ColorRED);
  auto shape = rect(recording, 0, 0, 10);
  shape.animate("x").animate("y");
  recording.addRect(paint, shape);
  const auto x = shape.ids["x"];
  const auto y = shape.ids["y"];
  recording.read([&](Writer &write) {
    write(x, 0.0f);
    write(y, 0.0f);
  });
  Probe probe;
  {
    ValueStore::Read older(recording.store(), std::vector{x, y});
    Writer writeOlder(older, {x, y});
    // It starts later, ends first, and changes x only.
    readValues(recording.store(), {x}, [&](Writer &write) { write(x, 20.0f); });
    writeOlder(x, 10.0f);
    writeOlder(y, 30.0f);
    older.publish();
  }
  probe.draw(recording);
  expect(probe.rect.x() == 20.0f, "the read that started last wins");
  expect(probe.rect.y() == 30.0f, "the values only one of them read stay");
  {
    ValueStore::Read older(recording.store(), std::vector{x, y});
    Writer writeOlder(older, {x, y});
    readValues(recording.store(), {x}, [&](Writer &write) { write(x, 20.0f); });
    writeOlder(x, 5.0f);
    writeOlder(y, 5.0f);
    older.publish();
  }
  probe.draw(recording);
  expect(probe.rect.x() == 20.0f && probe.rect.y() == 5.0f,
         "even when it found the value unchanged");
  {
    ValueStore::Read dropped(recording.store(), std::vector{x});
    Writer(dropped, {x})(x, 1.0f);
  }
  probe.draw(recording);
  expect(probe.rect.x() == 20.0f, "a read that is not published is dropped");
}

void testFreedCells() {
  auto store = std::make_shared<ValueStore>();
  auto object = std::make_shared<int>(0);
  const auto id = ValueStore::nextValueID();
  {
    ValueStore::CellRefs refs(store);
    refs.add<std::vector<std::shared_ptr<int>>>(
        id, &typeTag<std::vector<std::shared_ptr<int>>>);
    readValues(store, {id}, [&](Writer &write) {
      write(id, std::vector<std::shared_ptr<int>>{object});
    });
    expect(object.use_count() == 2, "the store holds the object");
  }
  expect(object.use_count() == 1 && store->cellCount() == 0,
         "an object goes away with the last recording that reads it");

  int32_t cell = -1;
  {
    ValueStore::CellRefs refs(store);
    cell = refs.add<float>(id, &typeTag<float>).cell;
    readValues(store, {id}, [&](Writer &write) { write(id, 7.0f); });
  }
  ValueStore::CellRefs refs(store);
  const auto other = ValueStore::nextValueID();
  const auto &reused = refs.add<float>(other, &typeTag<float>);
  expect(reused.cell == cell, "the words of a freed cell are used again");
  expect(store->values()->read<uint64_t>(reused.version) == 0,
         "and hold no value for the next one");

  // Freed while a read is still going to write to it.
  auto late = std::make_unique<ValueStore::CellRefs>(store);
  late->add<float>(id, &typeTag<float>);
  {
    ValueStore::Read read(store, std::vector<ValueStore::ValueID>{id});
    late.reset();
    Writer(read, {id})(id, 3.0f);
    read.publish();
    expect(store->cellCount() == 2, "a read keeps its cells until it is over");
  }
  expect(store->cellCount() == 1, "and frees them then");
}

// Commits, reads (some failing) and replays at once: a recording that is
// ready never draws a value whose read failed, or half of a read. run.sh runs
// this under the thread sanitizer.
void testConcurrentCommits() {
  auto store = std::make_shared<ValueStore>();
  const auto x = ValueStore::nextValueID();
  const auto size = ValueStore::nextValueID();
  const auto record = [&]() {
    auto recording = std::make_shared<TestRecording>(store);
    auto paint = color(*recording, SK_ColorRED);
    auto shape = recording->props();
    shape.animate("x", x).animate("width", size);
    shape.set("height", std::optional<float>(10.0f));
    recording->addRect(paint, shape);
    return recording->finish();
  };
  std::mutex mutex;
  auto current = record();
  const auto reader = store->openReader({x, size});
  const auto read = [&](int i) {
    ValueStore::Read values(store, reader);
    Writer write(values, {x, size});
    const auto value = static_cast<float>(i % 90 + 1);
    write(x, value);
    if (i % 5 == 0) {
      // Both fail together, as a bad shared value that drives both would.
      write.fail(x);
      write.fail(size);
    } else {
      write(size, std::optional<float>(value));
    }
    values.publish();
  };
  read(1);
  std::atomic<bool> done{false};
  std::atomic<int> torn{0};
  std::atomic<int> replays{0};
  std::thread renderThread([&]() {
    Probe probe;
    while (!done.load()) {
      std::shared_ptr<Recording> recording;
      {
        std::lock_guard<std::mutex> lock(mutex);
        recording = current;
      }
      if (recording->isReady()) {
        probe.draw(*recording);
        replays++;
        if (probe.rect.width() < 1) {
          torn++;
        }
      }
    }
  });
  std::thread uiThread([&]() {
    for (int i = 1; !done.load(); i++) {
      read(i);
    }
  });
  for (int i = 0; i < 5000; i++) {
    auto next = record();
    next->useCurrentValues();
    std::lock_guard<std::mutex> lock(mutex);
    current = std::move(next);
  }
  done = true;
  renderThread.join();
  uiThread.join();
  expect(replays.load() > 0, "the replays ran");
  expect(torn.load() == 0, "no replay without a value");
  current.reset();
  expect(store->cellCount() == 0, "every cell was freed");
}

// What keeps a replacement from pairing its image with an inherited null rect.
void testImageDimensions() {
  auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(10, 10));
  surface->getCanvas()->clear(SK_ColorRED);
  const std::optional<sk_sp<SkImage>> image = surface->makeImageSnapshot();
  TestRecording recording;
  auto none = recording.props();
  expect(!ImageCmd(none).props.validationError(nullptr),
         "a node without an image needs no dimensions");
  auto bare = recording.props();
  bare.set("image", image);
  expect(ImageCmd(bare).props.validationError(nullptr) != nullptr,
         "an image needs dimensions");
  auto sized = recording.props();
  sized.set("image", image).set("fit", std::string("fill"));
  sized.set("rect", std::optional<SkRect>(SkRect::MakeWH(20, 20)));
  expect(!ImageCmd(sized).props.validationError(nullptr),
         "a rect gives an image its dimensions");
  recording.add<ImageCmd>(sized);
  Raster raster;
  raster.draw(recording);
  expect(raster.at(15, 15) == SK_ColorRED, "the image fills its rect");
}

} // namespace

int main() {
  testStaticScene();
  testAnimatedValues();
  testObjectSlot();
  testZIndex();
  testDerivedObjects();
  testConcurrentReplays();
  testOverlappingReads();
  testFreedCells();
  testConcurrentCommits();
  testImageDimensions();
  if (failures > 0) {
    return 1;
  }
  std::printf("RecordingTest: all checks passed\n");
  return 0;
}
