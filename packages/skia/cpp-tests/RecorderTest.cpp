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
    recorder.restoreGroup();
  };
)JS";

/** A recording made by `script`, the body of a function of the recorder. */
class Scene {
public:
  Scene(jsi::Runtime &runtime, const char *script)
      : _runtime(runtime),
        _wrapper(std::make_shared<RNSkia::JSIRecorder>(nullptr)),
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

  /** What the mapper does: reads the shared values, in slot order. */
  std::optional<std::string> read() {
    return recorder->readUpdates(
        _runtime, get("values").asObject(_runtime).asArray(_runtime));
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
  jsi::Object run(const char *script) {
    auto source = std::string(kPrelude) + script + "\n})";
    auto function = _runtime
                        .evaluateJavaScript(std::make_shared<jsi::StringBuffer>(
                                                std::move(source)),
                                            "scene.js")
                        .asObject(_runtime)
                        .asFunction(_runtime);
    return function.call(_runtime, RNSkia::makeJsiObject(_runtime, _wrapper))
        .asObject(_runtime);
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

void testRecorderID(jsi::Runtime &runtime) {
  Scene scene(runtime, "return { id: recorder.getID() };");
  expect(scene.get("id").asNumber() == scene.recorder->id,
         "getID returns the ID used to match updates to the recording");
}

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
  expect(scene.recorder->variables.empty(), "no shared value was recorded");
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
  expect(ctx.values == nullptr && ctx.cache == nullptr &&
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

// A recording that replaces another one in its view takes the values that
// one read last, for the shared values both read (Recorder::inheritValues),
// and the updates of its mapper from there on.
void testInheritedValues(jsi::Runtime &runtime) {
  Scene first(runtime, R"JS(
    var x = sv(0);
    var other = sv(0);
    var position = sv({ x: 0 });
    rect({ x: x, y: other, width: 10, height: 10, color: "red" });
    rect({ x: { __sv: position, __key: "x" }, y: 30, width: 10, height: 10,
           color: "red" });
    globalThis.first = { id: recorder.getID(), x: x, other: other,
                         position: position };
    return { x: x, other: other, position: position,
             values: recorder.getSharedValues() };
  )JS");
  // The slots of `first`: x, other, position.
  const char *kReplacement = R"JS(
    var first = globalThis.first;
    rect({ x: first.other, y: 20, width: 10, height: 10, color: "red" });
    rect({ x: first.x, y: 0, width: 10, height: 10, color: "blue" });
    rect({ x: { __sv: first.position, __key: "x" }, y: 30, width: 10,
           height: 10, color: "blue" });
    recorder.setPredecessor(first.id, [1, 0, 2]);
    return { values: recorder.getSharedValues() };
  )JS";
  {
    Scene early(runtime, kReplacement);
    expect(!early.recorder->inheritValues(*first.recorder),
           "nothing is taken from a recording that has read nothing");
    expect(!early.recorder->isReady(), "and the recording still waits");
    expect(!early.recorder->takesUpdatesOf(first.recorder->id),
           "and takes its own updates only");
  }
  first.set("x", "20");
  first.set("other", "10");
  first.set("position", "{ x: 20 }");
  first.read();

  Scene second(runtime, kReplacement);
  expect(!second.recorder->isReady(), "a recording arrives without values");
  expect(second.recorder->inheritValues(*first.recorder),
         "it takes those of the recording it replaces");
  expect(second.recorder->isReady(), "and is ready without a read");
  expect(second.draw(25, 5) == SK_ColorBLUE,
         "a value goes to the property the shared value drives here");
  expect(second.draw(15, 25) == SK_ColorRED,
         "whatever the order the shared values are read in");
  expect(second.draw(25, 35) == SK_ColorBLUE, "a selector takes its key");
  expect(first.draw(25, 15) == SK_ColorRED,
         "the recording replaced is left as it was");

  // The mapper of `first` still runs: its updates are for `second` too.
  expect(second.recorder->takesUpdatesOf(first.recorder->id) &&
             second.recorder->takesUpdatesOf(second.recorder->id) &&
             !second.recorder->takesUpdatesOf(first.recorder->id + 100),
         "it takes the updates of that recording and its own");
  first.set("x", "30");
  first.set("other", "0");
  expect(
      !second.recorder
           ->readPredecessorUpdates(
               runtime, first.get("values").asObject(runtime).asArray(runtime))
           .has_value(),
      "an update of the previous mapper reads");
  expect(second.draw(35, 5) == SK_ColorBLUE &&
             second.draw(5, 25) == SK_ColorRED,
         "in the slot order of that recording");
  expect(second.recorder->isReady(), "and leaves the recording ready");

  // Its own mapper takes over, in its own slot order.
  first.set("x", "0");
  expect(!second.read().has_value() && second.draw(5, 5) == SK_ColorBLUE,
         "its own updates read as before");

  struct Case {
    const char *script;
    const char *what;
  };
  for (const auto &[script, what] : {
           Case{R"JS(
             rect({ x: globalThis.first.x, y: 0, width: 10, height: 10 });
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken without a predecessor"},
           Case{R"JS(
             rect({ x: globalThis.first.x, y: 0, width: 10, height: 10 });
             recorder.setPredecessor(globalThis.first.id + 100, [0]);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken from another recording than the predecessor"},
           Case{R"JS(
             rect({ x: globalThis.first.x, y: sv(0), width: 10, height: 10 });
             recorder.setPredecessor(globalThis.first.id, [0, -1]);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken with a shared value the predecessor lacks"},
           Case{R"JS(
             rect({ x: 0, y: 0, width: 10, height: 10,
                    color: globalThis.first.x });
             recorder.setPredecessor(globalThis.first.id, [0]);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken for a type the predecessor does not read"},
           Case{R"JS(
             rect({ x: { __sv: globalThis.first.position, __key: "y" }, y: 0,
                    width: 10, height: 10 });
             recorder.setPredecessor(globalThis.first.id, [2]);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken for a key the predecessor does not read"},
           Case{R"JS(
             rect({ x: globalThis.first.x, y: 0, width: 10, height: 10 });
             recorder.setPredecessor(globalThis.first.id, [7]);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken from a slot the predecessor does not have"},
           Case{R"JS(
             rect({ x: globalThis.first.x, y: 0, width: 10, height: 10 });
             recorder.setPredecessor(globalThis.first.id, []);
             return { values: recorder.getSharedValues() };
           )JS",
                "nothing is taken without a slot per shared value"},
       }) {
    Scene scene(runtime, script);
    expect(!scene.recorder->inheritValues(*first.recorder) &&
               !scene.recorder->isReady() &&
               !scene.recorder->takesUpdatesOf(first.recorder->id),
           what);
  }

  // A predecessor whose last read failed holds a value that is not the
  // shared value's.
  first.set("x", "'not a number'");
  expect(first.read().has_value(), "the read of the predecessor fails");
  Scene late(runtime, kReplacement);
  expect(!late.recorder->inheritValues(*first.recorder) &&
             !late.recorder->isReady(),
         "nothing is taken from a recording whose read failed");
}

} // namespace

int main() {
  auto hermes = facebook::hermes::makeHermesRuntime();
  jsi::Runtime &runtime = *hermes;
  testRecorderID(runtime);
  testReads(runtime);
  testStaticScene(runtime);
  testSharedByProps(runtime);
  testErrors(runtime);
  testInvalidOptionalValue(runtime);
  testSelector(runtime);
  testObjectValues(runtime);
  testPicture(runtime);
  testPictureAfterMapper(runtime);
  testThrowingReplay(runtime);
  testMissingChildren(runtime);
  testInheritedValues(runtime);
  if (failures > 0) {
    return 1;
  }
  std::printf("RecorderTest: all checks passed\n");
  return 0;
}
