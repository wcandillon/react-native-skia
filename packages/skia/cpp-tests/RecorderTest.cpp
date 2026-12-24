// Host-side test of the recorder with a JS runtime (cpp/api/recorder/
// RNRecorder.h and JSIRecorder.h): scenes are recorded from JS, through the
// calls the scene graph visitor makes, with plain objects standing for the
// Reanimated shared values, then read and replayed from here as a view does.
// It checks what a recording guarantees about its shared values: no frame
// before the first read, a read is drawn by the next replay, an invalid value
// is reported once and leaves its property alone, selectors.
//
// It takes Hermes and Skia: run.sh builds it on a Mac where CocoaPods
// installed Hermes for the example app, and skips it elsewhere.

#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <hermes/hermes.h>
#include <jsi/jsi.h>

#include "api/recorder/JSIRecorder.h"

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"

namespace jsi = facebook::jsi;

namespace {

int failures = 0;

void expect(bool condition, const char *what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    failures++;
  }
}

// What every scene starts with: a shared value as the recorder sees one, and
// a rectangle recorded the way the visitor records a <Rect>.
const char *kPrelude = R"JS(
(function (recorder) {
  var sv = function (value) {
    return { _isReanimatedSharedValue: true, value: value };
  };
  var rect = function (props) {
    recorder.saveGroup();
    recorder.savePaint({ color: props.color }, false);
    recorder.materializePaint();
    recorder.drawRect(props);
    recorder.restorePaint();
    return recorder.restoreGroup();
  };
  // Adds nodes by their handles; the handles, 0 for those to record again.
  var retain = function () {
    var handles = new Float64Array(arguments);
    var all = recorder.retain(handles.buffer, handles.length);
    return { all: all, handles: Array.from(handles).join() };
  };
)JS";

/** A recording made by `script`, the body of a function of the recorder. */
class Scene {
public:
  Scene(jsi::Runtime &runtime, const char *script,
        std::shared_ptr<RNSkia::ValueStore> store = nullptr)
      : Scene(runtime, script, storeWith(std::move(store))) {}

  Scene(jsi::Runtime &runtime, const char *script,
        const std::shared_ptr<RNSkia::CanvasStore> &store)
      : _runtime(runtime),
        _wrapper(std::make_shared<RNSkia::JSIRecorder>(nullptr, store)),
        recorder(_wrapper->getObject()), _result(run(script)) {}

  /** What the script returned under `name`. */
  jsi::Value get(const char *name) {
    return _result.getProperty(_runtime, name);
  }

  /** Sets the value of the shared value the script returned under `name`. */
  void set(const char *name, const char *expression) {
    auto value =
        _runtime.evaluateJavaScript(std::make_shared<jsi::StringBuffer>(
                                        std::string("(") + expression + ")"),
                                    "value.js");
    get(name).asObject(_runtime).setProperty(_runtime, "value", value);
  }

  /** What the mapper does: reads the shared values, in their order. */
  std::optional<std::string> read() { return read(recorder->openReader()); }

  std::optional<std::string> read(double readerId) {
    const auto [isKnown, error] = recorder->readUpdates(
        _runtime, readerId, get("values").asObject(_runtime).asArray(_runtime));
    expect(isKnown, "the reader is known");
    return error;
  }

  /** Replays into 40 by 40 white pixels; the color at a pixel. */
  SkColor draw(int x, int y) {
    auto *canvas = _surface->getCanvas();
    canvas->clear(SK_ColorWHITE);
    RNSkia::DrawingCtx ctx(canvas);
    recorder->play(&ctx);
    SkPixmap pixmap;
    _surface->peekPixels(&pixmap);
    return pixmap.getColor(x, y);
  }

private:
  static std::shared_ptr<RNSkia::CanvasStore>
  storeWith(std::shared_ptr<RNSkia::ValueStore> values) {
    auto store = std::make_shared<RNSkia::CanvasStore>();
    if (values != nullptr) {
      store->values = std::move(values);
    }
    return store;
  }

  jsi::Object run(const char *script) {
    // The IDs of the shared values, as the container keeps them.
    auto global = _runtime.global();
    if (!global.hasProperty(_runtime, "ids")) {
      global.setProperty(_runtime, "ids",
                         global.getPropertyAsFunction(_runtime, "WeakMap")
                             .callAsConstructor(_runtime));
    }
    recorder->variables.setIDs(RNSkia::SharedValueIDs(
        _runtime, global.getPropertyAsObject(_runtime, "ids")));
    auto source = std::string(kPrelude) + script + "\n})";
    auto function = _runtime
                        .evaluateJavaScript(std::make_shared<jsi::StringBuffer>(
                                                std::move(source)),
                                            "scene.js")
                        .asObject(_runtime)
                        .asFunction(_runtime);
    auto object = RNSkia::makeJsiObject(_runtime, _wrapper);
    auto result = function.call(_runtime, object).asObject(_runtime);
    // As the container does: the wrapper would otherwise hold the recording
    // until it is collected.
    object.asObject(_runtime)
        .getPropertyAsFunction(_runtime, "dispose")
        .callWithThis(_runtime, object.asObject(_runtime));
    return result;
  }

  jsi::Runtime &_runtime;
  std::shared_ptr<RNSkia::JSIRecorder> _wrapper;

public:
  std::shared_ptr<RNSkia::Recorder> recorder;

private:
  jsi::Object _result;
  sk_sp<SkSurface> _surface =
      SkSurfaces::Raster(SkImageInfo::MakeN32Premul(40, 40));
};

// A red square of 10 at (x, 0), x driven by a shared value.
const char *kMovingSquare = R"JS(
  var x = sv(0);
  rect({ x: x, y: 0, width: 10, height: 10, color: "red" });
  return { x: x, values: recorder.getSharedValues() };
)JS";

void testReads(jsi::Runtime &runtime) {
  Scene scene(runtime, kMovingSquare);
  expect(!scene.recorder->isReady(), "no frame before the first read");
  expect(!scene.read().has_value(), "the first read succeeds");
  expect(scene.recorder->isReady(), "ready once every value was read");
  expect(scene.draw(5, 5) == SK_ColorRED, "the first read is drawn");

  scene.set("x", "20");
  expect(scene.draw(5, 5) == SK_ColorRED, "a value is drawn once it is read");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorWHITE, "the square moved");
  expect(scene.draw(25, 5) == SK_ColorRED, "the second read is drawn");
}

void testStaticScene(jsi::Runtime &runtime) {
  Scene scene(runtime, R"JS(
    rect({ x: 0, y: 0, width: 10, height: 10, color: "red" });
    return { values: recorder.getSharedValues() };
  )JS");
  expect(!scene.recorder->isAnimated(), "no shared value was recorded");
  expect(scene.recorder->isReady(), "a static scene is ready as recorded");
  expect(scene.draw(5, 5) == SK_ColorRED, "a static scene is drawn");
}

void testSharedByProps(jsi::Runtime &runtime) {
  // One shared value for two props, and two props of the paint.
  Scene scene(runtime, R"JS(
    var offset = sv(0);
    var color = sv("red");
    rect({ x: offset, y: offset, width: 10, height: 10, color: color });
    return { offset: offset, color: color,
             values: recorder.getSharedValues() };
  )JS");
  expect(scene.get("values").asObject(runtime).asArray(runtime).size(runtime) ==
             2,
         "a shared value gets one slot whatever the props it drives");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorRED, "the square is at the origin");
  scene.set("offset", "20");
  scene.set("color", "'blue'");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorWHITE, "both props follow the value");
  expect(scene.draw(25, 25) == SK_ColorBLUE, "the color follows its value");
}

void testErrors(jsi::Runtime &runtime) {
  Scene scene(runtime, kMovingSquare);
  scene.set("x", "20");
  scene.read();

  scene.set("x", "'nope'");
  expect(scene.read().has_value(), "an invalid value is reported");
  expect(!scene.read().has_value(), "the same failure is reported once");
  expect(scene.recorder->readError().has_value(), "the error is kept");
  expect(scene.draw(25, 5) == SK_ColorRED,
         "an invalid value leaves the property as it was");

  scene.set("x", "0");
  expect(!scene.read().has_value(), "a valid value reads again");
  expect(!scene.recorder->readError().has_value(), "the error is cleared");
  expect(scene.draw(5, 5) == SK_ColorRED, "the valid value is drawn");

  scene.set("x", "'nope'");
  expect(scene.read().has_value(),
         "a failure after a success is reported again");

  Scene unread(runtime, kMovingSquare);
  unread.set("x", "'nope'");
  unread.read();
  expect(!unread.recorder->isReady(),
         "not ready before a read of every value succeeds");
  unread.set("x", "0");
  unread.read();
  expect(unread.recorder->isReady(), "ready after it");
}

// The width of a rectangle may be unset (it can be given as a rect), but an
// update must not be able to unset it with a value that is not a number.
const char *kGrowingSquare = R"JS(
  var width = sv(10);
  rect({ x: 0, y: 0, width: width, height: 10, color: "red" });
  return { width: width, values: recorder.getSharedValues() };
)JS";

void testInvalidOptionalValue(jsi::Runtime &runtime) {
  Scene scene(runtime, kGrowingSquare);
  scene.set("width", "30");
  expect(!scene.read().has_value(), "a size reads");
  expect(scene.draw(25, 5) == SK_ColorRED, "the size is drawn");

  for (const char *invalid : {"'nope'", "({})"}) {
    scene.set("width", invalid);
    expect(scene.read().has_value(), "an invalid size is reported");
    expect(scene.draw(25, 5) == SK_ColorRED,
           "an invalid size leaves the property as it was");
    scene.set("width", "30");
    scene.read();
  }

  scene.set("width", "null");
  expect(!scene.read().has_value(), "null unsets a property that may be unset");
  bool threw = false;
  try {
    scene.draw(25, 5);
  } catch (const std::runtime_error &error) {
    threw = std::string(error.what()) == "Invalid properties received for Rect";
  }
  expect(threw, "a rectangle without a size says so when it replays");
}

void testSelector(jsi::Runtime &runtime) {
  Scene scene(runtime, R"JS(
    var position = sv({ x: 20 });
    rect({ x: { __sv: position, __key: "x" }, y: 0, width: 10, height: 10,
           color: "red" });
    return { position: position, values: recorder.getSharedValues() };
  )JS");
  expect(!scene.read().has_value(), "a selector reads");
  expect(scene.recorder->isReady(), "a selector makes the recording ready");
  expect(scene.draw(25, 5) == SK_ColorRED, "the key of the value is read");

  scene.set("position", "{ x: 0 }");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorRED, "the key follows the value");

  for (const char *value : {"{}", "{ x: undefined }", "{ x: null }",
                            "{ x: function () {} }", "5"}) {
    scene.set("position", value);
    expect(!scene.read().has_value(), "a missing key is not an error");
    expect(scene.draw(5, 5) == SK_ColorRED,
           "a missing key leaves the property as it was");
  }
}

void testObjectValues(jsi::Runtime &runtime) {
  // A path and a transform held by shared values.
  Scene scene(runtime, R"JS(
    var path = sv("M 0 0 L 10 0 L 10 10 L 0 10 Z");
    var transform = sv([{ translateX: 0 }]);
    recorder.saveGroup();
    recorder.saveCTM({ transform: transform });
    recorder.savePaint({ color: "red" }, false);
    recorder.materializePaint();
    recorder.drawPath({ path: path, start: 0, end: 1 });
    recorder.restorePaint();
    recorder.restoreCTM();
    recorder.restoreGroup();
    return { path: path, transform: transform,
             values: recorder.getSharedValues() };
  )JS");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorRED, "the path of the value is drawn");
  scene.set("path", "'M 0 20 L 10 20 L 10 30 L 0 30 Z'");
  scene.read();
  expect(scene.draw(5, 5) == SK_ColorWHITE, "the path changed");
  expect(scene.draw(5, 25) == SK_ColorRED, "the new path is drawn");
  scene.set("transform", "[{ translateX: 20 }]");
  scene.read();
  expect(scene.draw(25, 25) == SK_ColorRED, "the transform is applied");
}

void testStrokeOptions(jsi::Runtime &runtime) {
  // An angle that points up to (20, 10): what is drawn above it, at two
  // heights, depends on the join.
  const auto draw = [&](const std::string &stroke) {
    const auto script = R"JS(
      recorder.saveGroup();
      recorder.savePaint({ color: "red" }, false);
      recorder.materializePaint();
      recorder.drawPath({ path: "M 10 30 L 20 10 L 30 30", start: 0, end: 1,
                          stroke: )JS" +
                        stroke + R"JS( });
      recorder.restorePaint();
      recorder.restoreGroup();
      return {};
    )JS";
    Scene scene(runtime, script.c_str());
    return std::pair(scene.draw(20, 5) != SK_ColorWHITE,
                     scene.draw(20, 7) != SK_ColorWHITE);
  };
  const auto miter = std::pair(true, true);
  const auto round = std::pair(false, true);
  const auto bevel = std::pair(false, false);
  expect(draw("{ width: 6 }") == miter, "a path is stroked with a miter join");
  expect(draw("{ width: 6, miter_limit: 1 }") == bevel,
         "the miter limit of the stroke options applies");
  expect(draw("{ width: 6, join: 1 }") == round,
         "a join can be a value of StrokeJoin");
  expect(draw("{ width: 6, join: 'round', cap: undefined }") == round,
         "a join can be a name, and an option undefined");
  // Like Skia.Path.Stroke, which returns null for it
  expect(draw("{ width: -5 }") == bevel,
         "an invalid width leaves the path unstroked");
}

void testPicture(jsi::Runtime &runtime) {
  // Offscreen: makePicture() reads the shared values the recording holds.
  Scene scene(runtime, R"JS(
    var x = sv(20);
    rect({ x: x, y: 0, width: 10, height: 10, color: "red" });
    var picture = recorder.makePicture();
    var afterTaking = "no error";
    recorder.getSharedValues();
    try {
      recorder.drawRect({ x: sv(0), y: 0, width: 10, height: 10 });
    } catch (e) {
      afterTaking = String(e.message);
    }
    return { picture: picture, afterTaking: afterTaking };
  )JS");
  expect(scene.recorder->isReady(), "makePicture() read the shared values");
  expect(scene.draw(25, 5) == SK_ColorRED, "with their current values");
  expect(scene.get("afterTaking")
                 .asString(runtime)
                 .utf8(runtime)
                 .find("after getSharedValues") != std::string::npos,
         "no shared value is recorded after getSharedValues()");

  bool threw = false;
  try {
    Scene taken(runtime, R"JS(
      rect({ x: sv(0), y: 0, width: 10, height: 10, color: "red" });
      recorder.getSharedValues();
      return { picture: recorder.makePicture() };
    )JS");
  } catch (const jsi::JSError &) {
    threw = true;
  }
  expect(threw, "makePicture() throws once the values were taken unread");
}

void testPictureAfterMapper(jsi::Runtime &runtime) {
  // Once the mapper reads the values, a JS read has nothing to read: it must
  // not publish, or it could undo a read of the mapper, and its error stays.
  Scene scene(runtime, kMovingSquare);
  scene.set("x", "20");
  scene.read();
  scene.set("x", "'nope'");
  scene.read();
  expect(!scene.recorder->readSharedValues(runtime).has_value(),
         "a JS read without shared values reads nothing");
  expect(scene.recorder->readError().has_value(),
         "a JS read without shared values keeps the error of the mapper");
  expect(scene.draw(25, 5) == SK_ColorRED,
         "a JS read without shared values keeps the values of the mapper");
}

void testThrowingReplay(jsi::Runtime &runtime) {
  // A command that throws during the replay: the context lets go of the
  // values of the replay all the same.
  Scene scene(runtime, R"JS(
    rect({ x: sv(0), y: 0, width: 10, height: 10, color: "red" });
    recorder.drawRRect({});
    return { values: recorder.getSharedValues() };
  )JS");
  scene.read();
  SkCanvas canvas(SkBitmap{});
  RNSkia::DrawingCtx ctx(&canvas);
  bool threw = false;
  try {
    scene.recorder->play(&ctx);
  } catch (const std::exception &) {
    threw = true;
  }
  expect(threw, "the invalid rounded rect throws");
  expect(ctx.values == nullptr && !ctx.hasCache &&
             ctx.statefulResources == nullptr,
         "a replay that throws unsets the context");
}

void testMissingChildren(jsi::Runtime &runtime) {
  // A Skottie whose animation is selected by a key that is not there yet,
  // and a displacement map without its shader: both draw nothing.
  Scene scene(runtime, R"JS(
    var anim = sv({});
    recorder.saveGroup();
    recorder.drawSkottie({ animation: { __sv: anim, __key: "anim" },
                           frame: 0 });
    recorder.restoreGroup();
    recorder.saveGroup();
    recorder.savePaint({ color: "red" }, false);
    recorder.pushImageFilter("skDisplacementMapImageFilter",
                             { channelX: "r", channelY: "g", scale: 10 });
    recorder.materializePaint();
    recorder.drawRect({ x: 0, y: 0, width: 10, height: 10 });
    recorder.restorePaint();
    recorder.restoreGroup();
    return { values: recorder.getSharedValues() };
  )JS");
  expect(!scene.read().has_value(), "a missing key is not an error");
  expect(scene.recorder->isReady(), "the recording is ready");
  expect(scene.draw(5, 5) == SK_ColorRED,
         "the rect without the displacement map is drawn");
}

// A recording of a canvas goes on with the values read for the one before it,
// for the shared values both read.
void testSharedStore(jsi::Runtime &runtime) {
  Scene first(runtime, R"JS(
    var x = sv(0);
    var other = sv(0);
    var position = sv({ x: 0 });
    rect({ x: x, y: other, width: 10, height: 10, color: "red" });
    rect({ x: { __sv: position, __key: "x" }, y: 30, width: 10, height: 10,
           color: "red" });
    globalThis.first = { x: x, other: other, position: position };
    return { x: x, other: other, position: position,
             values: recorder.getSharedValues() };
  )JS");
  const auto store = first.recorder->store();
  const char *kNext = R"JS(
    var first = globalThis.first;
    rect({ x: first.other, y: 20, width: 10, height: 10, color: "red" });
    rect({ x: first.x, y: 0, width: 10, height: 10, color: "blue" });
    rect({ x: { __sv: first.position, __key: "x" }, y: 30, width: 10,
           height: 10, color: "blue" });
    return { values: recorder.getSharedValues() };
  )JS";
  {
    Scene early(runtime, kNext, store);
    expect(!early.recorder->useCurrentValues() && !early.recorder->isReady(),
           "a recording waits when nothing was read yet");
    first.read();
    expect(early.recorder->isReady(),
           "a read for another recording of the store makes it ready");
  }
  first.set("x", "20");
  first.set("other", "10");
  first.set("position", "{ x: 20 }");
  const auto reader = first.recorder->openReader();
  first.read(reader);

  const auto cells = store->cellCount();
  Scene second(runtime, kNext, store);
  expect(store->cellCount() == cells, "both read the same cells");
  expect(!second.recorder->isReady(), "not ready before it is asked");
  expect(second.recorder->useCurrentValues() && second.recorder->isReady(),
         "ready without a read");
  expect(second.draw(25, 5) == SK_ColorBLUE,
         "a value goes to the property the shared value drives here");
  expect(second.draw(15, 25) == SK_ColorRED,
         "whatever the order the shared values are read in");
  expect(second.draw(25, 35) == SK_ColorBLUE, "a selector takes its key");
  expect(first.draw(25, 15) == SK_ColorRED, "the first one is as it was");

  // The mapper started for `first` goes on, and reads for `second` too.
  first.set("x", "30");
  first.set("other", "0");
  expect(!first.read(reader).has_value(), "the mapper reads again");
  expect(second.draw(35, 5) == SK_ColorBLUE &&
             second.draw(5, 25) == SK_ColorRED,
         "its values are for every recording of the store");

  struct Case {
    const char *script;
    const char *what;
  };
  for (const auto &[script, what] : {
           Case{R"JS(
             rect({ x: globalThis.first.x, y: sv(0), width: 10, height: 10 });
             return { values: recorder.getSharedValues() };
           )JS",
                "a recording waits for a shared value never read"},
           Case{R"JS(
             rect({ x: 0, y: 0, width: 10, height: 10,
                    color: globalThis.first.x });
             return { values: recorder.getSharedValues() };
           )JS",
                "and for a type it was not read as"},
           Case{R"JS(
             rect({ x: { __sv: globalThis.first.position, __key: "y" }, y: 0,
                    width: 10, height: 10 });
             return { values: recorder.getSharedValues() };
           )JS",
                "and for a key it was not read by"},
       }) {
    Scene scene(runtime, script, store);
    expect(!scene.recorder->useCurrentValues() && !scene.recorder->isReady(),
           what);
  }
  expect(store->cellCount() == cells,
         "the cells of a recording go away with it");

  // A value that could not be read is not the one of the shared value.
  first.set("x", "'not a number'");
  expect(first.read().has_value(), "the read fails");
  Scene late(runtime, kNext, store);
  expect(!late.recorder->useCurrentValues() && !late.recorder->isReady(),
         "a recording waits for a value whose read failed");
  expect(second.draw(35, 5) == SK_ColorBLUE,
         "one that drew the value before keeps it");
  first.set("x", "20");
  first.read();
  expect(late.recorder->isReady() && late.draw(25, 5) == SK_ColorBLUE &&
             second.draw(25, 5) == SK_ColorBLUE,
         "a read that succeeds is for both");
}

// Two properties read the same cell and have different defaults: each keeps
// its own until there is a value.
void testDefaults(jsi::Runtime &runtime) {
  Scene scene(runtime, R"JS(
    var data = sv({});
    var value = { __sv: data, __key: "v" };
    recorder.saveGroup();
    recorder.savePaint({ color: "red" }, false);
    recorder.materializePaint();
    recorder.drawPath({ path: "M 0 5 L 40 5 L 40 15 L 0 15 Z", start: value,
                        end: 1 });
    recorder.drawPath({ path: "M 0 25 L 40 25 L 40 35 L 0 35 Z", start: 0,
                        end: value });
    recorder.restorePaint();
    recorder.restoreGroup();
    return { data: data, values: recorder.getSharedValues() };
  )JS");
  scene.read();
  expect(scene.recorder->isReady(), "a key that is not there is not an error");
  expect(scene.recorder->store()->cellCount() == 1, "both read one cell");
}

void testSelectorsOfAStore(jsi::Runtime &runtime) {
  Scene first(runtime, R"JS(
    var data = sv({ x: 20, y: 10 });
    globalThis.group = data;
    rect({ x: {__sv: data, __key: "x"}, y: {__sv: data, __key: "y"},
           width: 10, height: 10, color: "red" });
    return { data: data, values: recorder.getSharedValues() };
  )JS");
  const auto store = first.recorder->store();
  first.read();
  const char *kNext = R"JS(
    var data = globalThis.group;
    rect({ x: {__sv: data, __key: "y"}, y: {__sv: data, __key: "x"},
           width: 10, height: 10, color: "blue" });
    rect({ x: {__sv: data, __key: "y"}, y: 30,
           width: 10, height: 10, color: "red" });
    return { values: recorder.getSharedValues() };
  )JS";
  Scene next(runtime, kNext, store);
  expect(next.recorder->useCurrentValues() &&
             next.draw(15, 25) == SK_ColorBLUE &&
             next.draw(15, 35) == SK_ColorRED,
         "reordered and repeated selectors match by key");

  for (const char *data : {"{y: 10}", "{x: null, y: 10}", "null"}) {
    first.set("data", data);
    first.read();
    expect(first.draw(25, 15) == SK_ColorRED,
           "the old property keeps its value");
    Scene missing(runtime, kNext, store);
    expect(!missing.recorder->useCurrentValues() &&
               !missing.recorder->isReady(),
           "a missing key has no value for a new recording");
    missing.read();
    expect(missing.recorder->isReady() && missing.draw(15, 25) == SK_ColorWHITE,
           "the new y starts unset");
    Scene again(runtime, kNext, store);
    expect(again.recorder->useCurrentValues(),
           "a key that never had a value has nothing to wait for");
  }
  first.set("data", "{ x: 10, y: 20 }");
  Scene recovered(runtime, kNext, store);
  recovered.read();
  Scene last(runtime, kNext, store);
  expect(last.recorder->useCurrentValues() && last.draw(25, 15) == SK_ColorBLUE,
         "a complete read is for the recordings that follow");
}

// A mapper outlives its recording until its stop reaches the UI thread.
void testReaders(jsi::Runtime &runtime) {
  Scene scene(runtime, kMovingSquare);
  const auto store = scene.recorder->store();
  const auto values = [&]() {
    return scene.get("values").asObject(runtime).asArray(runtime);
  };
  const auto oldest = scene.recorder->openReader();
  const auto previous = scene.recorder->openReader();
  const auto current = scene.recorder->openReader();
  expect(!scene.recorder->readUpdates(runtime, oldest, values()).isKnown,
         "a reader two generations old is forgotten");
  expect(scene.recorder->readUpdates(runtime, previous, values()).isKnown &&
             scene.recorder->readUpdates(runtime, current, values()).isKnown,
         "the last two are known");
  Scene other(runtime, kMovingSquare);
  expect(!other.recorder->readUpdates(runtime, current, values()).isKnown &&
             !other.recorder->readUpdates(runtime, 0, values()).isKnown,
         "a reader belongs to one store");
}

void testCurrentArrays(jsi::Runtime &runtime) {
  Scene first(runtime, R"JS(
    var colors = sv(["red", "blue"]);
    globalThis.stops = colors;
    recorder.pushShader("skLinearGradient", {
      start: {x:0, y:0}, end: {x:10, y:0}, colors: colors, positions: [0, 1]
    }, 0);
    return { colors: colors, values: recorder.getSharedValues() };
  )JS");
  first.read();
  first.set("colors", "['red', 'red', 'red']");
  Scene gradient(runtime, R"JS(
    recorder.savePaint({}, false);
    recorder.pushShader("skLinearGradient", {
      start: {x:0, y:0}, end: {x:10, y:0},
      colors: globalThis.stops, positions: [0, 0.5, 1]
    }, 0);
    recorder.materializePaint();
    recorder.drawRect({x:0, y:0, width:10, height:10});
    recorder.restorePaint();
    return { values: recorder.getSharedValues() };
  )JS",
                 first.recorder->store());
  expect(!gradient.recorder->useCurrentValues() &&
             !gradient.recorder->isReady(),
         "new positions cannot be paired with the old gradient colors");
  gradient.read();
  expect(gradient.draw(5, 5) == SK_ColorRED,
         "the mapper supplies matching colors");

  const char *mesh = R"JS(
    var points = [{x:0,y:0}, {x:30,y:0}, {x:0,y:30}];
    var colors = globalThis.meshColors || sv(["blue", "blue", "blue"]);
    globalThis.meshColors = colors;
    recorder.drawVertices({ mode:"triangles", vertices:points, colors:colors });
    return { colors:colors, values:recorder.getSharedValues() };
  )JS";
  Scene triangle(runtime, mesh);
  triangle.read();
  Scene compatible(runtime, mesh, triangle.recorder->store());
  expect(compatible.recorder->useCurrentValues() &&
             compatible.draw(5, 5) == SK_ColorBLUE,
         "a compatible mesh draws with current colors");
  Scene larger(runtime, R"JS(
    recorder.drawVertices({mode:"triangleStrip", colors:globalThis.meshColors,
      vertices:[{x:0,y:0}, {x:30,y:0}, {x:0,y:30}, {x:30,y:30}]});
    return { values:recorder.getSharedValues() };
  )JS",
               triangle.recorder->store());
  expect(!larger.recorder->useCurrentValues() && !larger.recorder->isReady(),
         "a larger mesh waits for its colors");
  larger.read();
  bool rejected = false;
  try {
    larger.draw(5, 5);
  } catch (const std::invalid_argument &) {
    rejected = true;
  }
  expect(rejected, "a short colors array is rejected before MakeCopy");
  triangle.set("colors", "['red', 'red', 'red', 'red']");
  larger.read();
  expect(larger.draw(5, 5) == SK_ColorRED,
         "the larger mesh draws after the update");

  Scene small(runtime, R"JS(
    var points = sv([{x:0,y:0}, {x:30,y:0}, {x:0,y:30}]);
    globalThis.meshPoints = points;
    recorder.drawVertices({mode:"triangles", vertices:points,
      indices:[0, 1, 2]});
    return { points:points, values:recorder.getSharedValues() };
  )JS");
  small.read();
  small.set("points", "[{x:0,y:0}, {x:30,y:0}, {x:0,y:30}, {x:30,y:30}]");
  Scene grown(runtime, R"JS(
    recorder.drawVertices({mode:"triangles", vertices:globalThis.meshPoints,
      indices:[0, 1, 2, 1, 2, 3]});
    return { values:recorder.getSharedValues() };
  )JS",
              small.recorder->store());
  expect(!grown.recorder->useCurrentValues() && !grown.recorder->isReady(),
         "new indices cannot be paired with the old, shorter vertices");
  grown.read();
  expect(grown.draw(25, 25) == SK_ColorBLACK,
         "the mapper supplies the vertices the indices refer to");

  Scene empty(runtime, R"JS(
    recorder.drawVertices({mode:"triangles", colors:[], textures:[],
      vertices:[{x:0,y:0}, {x:30,y:0}, {x:0,y:30}]});
    return {};
  )JS");
  expect(empty.draw(5, 5) == SK_ColorBLACK,
         "a mesh with empty colors and textures draws with the paint");
}

// A node that has neither a rect nor dimensions fails its replay: it cannot
// take a null rect or width from the recording it replaces.
void testCurrentDimensions(jsi::Runtime &runtime) {
  const char *shapes[][3] = {
      {"drawRect", "{width: 10, height: 10, rect: v}", "{rect: v}"},
      {"drawOval", "{width: 10, height: 10, rect: v}", "{rect: v}"},
      {"drawRRect", "{width: 10, height: 10, r: 0, rect: v}", "{rect: v}"},
  };
  for (const auto &[draw, before, after] : shapes) {
    const auto script = [&](const char *props) {
      return std::string("var v = globalThis.box || sv(null);"
                         "globalThis.box = v; recorder.") +
             draw + "(" + props +
             "); return { box: v, values: recorder.getSharedValues() };";
    };
    runtime.global().setProperty(runtime, "box", jsi::Value::undefined());
    Scene first(runtime, script(before).c_str());
    expect(!first.read(), draw);
    first.set("box", std::string(draw) == "drawRRect"
                         ? "{rect: {x:0,y:0,width:20,height:20}, rx:0, ry:0}"
                         : "{x:0, y:0, width:20, height:20}");
    Scene next(runtime, script(after).c_str(), first.recorder->store());
    expect(!next.recorder->useCurrentValues() && !next.recorder->isReady(),
           draw);
    next.read();
    expect(next.draw(15, 10) != SK_ColorWHITE, draw);
    Scene again(runtime, script(after).c_str(), first.recorder->store());
    expect(again.recorder->useCurrentValues(), draw);
  }
}

void testCurrentUniforms(jsi::Runtime &runtime) {
  const auto setEffect = [&](const char *source) {
    auto result = SkRuntimeEffect::MakeForShader(SkString(source));
    runtime.global().setProperty(
        runtime, "effect",
        RNSkia::makeJsiObject(runtime,
                              std::make_shared<RNSkia::JsiSkRuntimeEffect>(
                                  nullptr, std::move(result.effect))));
  };
  setEffect("uniform float u; half4 main(float2 p) { return half4(u); }");
  const char *shader = R"JS(
    var uniforms = globalThis.inputs || sv({ u: 0 });
    globalThis.inputs = uniforms;
    recorder.savePaint({}, false);
    recorder.pushShader("skShader", {source: globalThis.effect, uniforms: uniforms}, 0);
    recorder.materializePaint();
    recorder.drawPaint();
    recorder.restorePaint();
    return { uniforms: uniforms, values: recorder.getSharedValues() };
  )JS";
  Scene first(runtime, shader);
  first.read();
  setEffect(
      "uniform float2 u; half4 main(float2 p) { return half4(u, 0, 1); }");
  first.set("uniforms", "{ u: [1, 0] }");
  Scene second(runtime, shader, first.recorder->store());
  expect(!second.recorder->useCurrentValues(),
         "a shader waits for uniforms of the new size");
  second.read();
  expect(second.draw(5, 5) == SK_ColorRED, "the new shader and uniforms agree");
  Scene third(runtime, shader, first.recorder->store());
  expect(third.recorder->useCurrentValues() && third.draw(5, 5) == SK_ColorRED,
         "a shader can still use matching uniforms");
}

/** Sets a global for the scripts of the scenes that follow. */
void setGlobal(jsi::Runtime &runtime, const char *name, jsi::Value value) {
  runtime.global().setProperty(runtime, name, std::move(value));
}

bool isAll(jsi::Runtime &runtime, Scene &scene, const char *name) {
  return scene.get(name).asObject(runtime).getProperty(runtime, "all").asBool();
}

// A recording takes the nodes that did not change from the one before it,
// with the shared values that drive them.
void testRetainedNodes(jsi::Runtime &runtime) {
  auto store = std::make_shared<RNSkia::CanvasStore>();
  auto first = std::make_unique<Scene>(runtime, R"JS(
    var x = sv(0);
    globalThis.moving = rect({ x: x, y: 0, width: 10, height: 10, color: "red" });
    // In a parent, for the animated node not to be at the top.
    recorder.saveGroup();
    rect({ x: 0, y: 20, width: 10, height: 10, color: "blue" });
    rect({ x: x, y: 30, width: 10, height: 10, color: "blue" });
    globalThis.parent = recorder.restoreGroup();
    var values = recorder.getSharedValues();
    globalThis.known = values;
    recorder.finish();
    return { x: x, values: values };
  )JS",
                                       store);
  const auto reader = first->recorder->openReader();
  first->read(reader);

  Scene second(runtime, R"JS(
    var retained = retain(moving, parent);
    var color = rect({ x: 20, y: 20, width: 10, height: 10, color: "green" });
    recorder.finish();
    return { retained: retained, values: recorder.getSharedValues(known) };
  )JS",
               store);
  expect(isAll(runtime, second, "retained"), "both nodes are retained");
  expect(second.recorder->isAnimated(), "a retained node stays animated");
  expect(second.recorder->useCurrentValues(), "its value is there");
  expect(second.recorder->isReading(reader), "its reader goes on");
  expect(second.get("values").asObject(runtime).asArray(runtime).size(
             runtime) == 1,
         "the shared value of retained nodes is handed out once");
  first->set("x", "20");
  first->read(reader);
  first.reset();
  expect(second.draw(5, 5) == SK_ColorWHITE &&
             second.draw(25, 5) == SK_ColorRED,
         "a retained node follows its shared value");
  expect(second.draw(5, 25) == SK_ColorBLUE &&
             second.draw(25, 35) == SK_ColorBLUE,
         "the nodes in a retained node are drawn");
  expect(second.draw(25, 25) != SK_ColorWHITE, "the new node is drawn");

  // Not in this one: its shared values are not known to the one after.
  Scene third(runtime, R"JS(
    rect({ x: 0, y: 0, width: 10, height: 10, color: "red" });
    recorder.finish();
    return { values: recorder.getSharedValues(known) };
  )JS",
              store);
  expect(!third.recorder->isAnimated(), "no shared value is left");
  Scene fourth(runtime, "return { retained: retain(moving) };", store);
  expect(!isAll(runtime, fourth, "retained"),
         "an animated node of an older recording is recorded again");
}

// A node lives as long as a recording that draws it, whatever JS holds.
void testReleasedNodes(jsi::Runtime &runtime) {
  auto store = std::make_shared<RNSkia::CanvasStore>();
  {
    Scene dropped(runtime, R"JS(
      globalThis.gone = rect({ x: sv(0), y: 0, width: 10, height: 10,
                               color: "red" });
      return {};
    )JS",
                  store);
    expect(store->values->cellCount() > 0, "the recording takes cells");
  }
  expect(store->values->cellCount() == 0, "they go with the recording");
  Scene keeps(runtime, R"JS(
    globalThis.kept = rect({ x: 0, y: 0, width: 10, height: 10, color: "red" });
    recorder.finish();
    return {};
  )JS",
              store);
  Scene scene(runtime, "return { retained: retain(kept, gone), kept: kept };",
              store);
  const auto retained = scene.get("retained").asObject(runtime);
  expect(!isAll(runtime, scene, "retained"), "a node that is gone is reported");
  expect(retained.getProperty(runtime, "handles")
                 .asString(runtime)
                 .utf8(runtime) == std::to_string(static_cast<int64_t>(
                                       scene.get("kept").asNumber())) +
                                       ",0",
         "only the handle of the node that is gone is cleared");

  // Another canvas does not know the node.
  Scene other(runtime, "globalThis.kept = 0; return { retained: retain(1) };",
              std::make_shared<RNSkia::CanvasStore>());
  expect(!isAll(runtime, other, "retained"), "a node belongs to its canvas");

  // Handles do not pile up as nodes come and go.
  for (int i = 0; i < 50; i++) {
    Scene next(runtime, R"JS(
      for (var i = 0; i < 100; i++) {
        rect({ x: 0, y: 0, width: 10, height: 10, color: "red" });
      }
      recorder.finish();
      return {};
    )JS",
               store);
  }
  expect(store->nodes->size() <= 1200, "the handles of dead nodes are freed");
}

// The canvas goes away: nothing keeps its last recording.
void testReleasedStore(jsi::Runtime &runtime) {
  auto store = std::make_shared<RNSkia::CanvasStore>();
  std::weak_ptr<RNSkia::NodeStore> nodes = store->nodes;
  std::weak_ptr<RNSkia::Recorder> last;
  {
    Scene scene(runtime, R"JS(
      rect({ x: 0, y: 0, width: 10, height: 10, color: "red" });
      recorder.finish();
      return {};
    )JS",
                store);
    last = scene.recorder;
  }
  expect(!last.expired(), "the store keeps the last recording");
  store.reset();
  expect(nodes.expired() && last.expired(), "both go with the canvas");
}

// A node whose props are the same is recorded again when an object in them
// was changed in place.
void testChangedSources(jsi::Runtime &runtime) {
  auto matrix = std::make_shared<SkMatrix>(SkMatrix::I());
  auto paint = std::make_shared<SkPaint>();
  setGlobal(
      runtime, "matrix",
      RNSkia::makeJsiObject(
          runtime, std::make_shared<RNSkia::JsiSkMatrix>(nullptr, *matrix)));
  setGlobal(runtime, "paint",
            RNSkia::makeJsiObject(runtime, std::make_shared<RNSkia::JsiSkPaint>(
                                               nullptr, *paint)));
  auto store = std::make_shared<RNSkia::CanvasStore>();
  const char *record = R"JS(
    recorder.saveGroup();
    recorder.saveGroup();
    recorder.saveCTM({ matrix: matrix });
    recorder.drawRect({ x: 0, y: 0, width: 10, height: 10 });
    recorder.restoreCTM();
    recorder.restoreGroup();
    globalThis.moved = recorder.restoreGroup();
    recorder.saveGroup();
    recorder.savePaint({ paint: paint }, false);
    recorder.materializePaint();
    recorder.drawRect({ x: 0, y: 30, width: 10, height: 10 });
    recorder.restorePaint();
    globalThis.painted = recorder.restoreGroup();
    recorder.finish();
    return {};
  )JS";
  Scene first(runtime, record, store);
  const char *retain = R"JS(
    var result = { moved: retain(moved), painted: retain(painted) };
    recorder.finish();
    return result;
  )JS";
  Scene same(runtime, retain, store);
  expect(isAll(runtime, same, "moved") && isAll(runtime, same, "painted"),
         "nodes with unchanged objects are retained");
  runtime.evaluateJavaScript(
      std::make_shared<jsi::StringBuffer>("matrix.translate(20, 0)"),
      "change.js");
  Scene translated(runtime, retain, store);
  expect(!isAll(runtime, translated, "moved"),
         "a node whose matrix changed is recorded again");
  expect(isAll(runtime, translated, "painted"), "the other is retained");
  runtime.evaluateJavaScript(
      std::make_shared<jsi::StringBuffer>("paint.setStrokeWidth(3)"),
      "change.js");
  Scene stroked(runtime, retain, store);
  expect(!isAll(runtime, stroked, "painted"),
         "a node whose paint changed is recorded again");
}

} // namespace

int main() {
  auto hermes = facebook::hermes::makeHermesRuntime();
  jsi::Runtime &runtime = *hermes;
  testReads(runtime);
  testStaticScene(runtime);
  testSharedByProps(runtime);
  testErrors(runtime);
  testInvalidOptionalValue(runtime);
  testSelector(runtime);
  testObjectValues(runtime);
  testStrokeOptions(runtime);
  testPicture(runtime);
  testPictureAfterMapper(runtime);
  testThrowingReplay(runtime);
  testMissingChildren(runtime);
  testSharedStore(runtime);
  testDefaults(runtime);
  testSelectorsOfAStore(runtime);
  testReaders(runtime);
  testCurrentArrays(runtime);
  testCurrentDimensions(runtime);
  testCurrentUniforms(runtime);
  testRetainedNodes(runtime);
  testReleasedNodes(runtime);
  testReleasedStore(runtime);
  testChangedSources(runtime);
  if (failures > 0) {
    return 1;
  }
  std::printf("RecorderTest: all checks passed\n");
  return 0;
}
