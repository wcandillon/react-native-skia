#pragma once

#include <algorithm>
#include <concepts>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include <include/core/SkBlurTypes.h>
#include <include/core/SkPaint.h>
#include <include/core/SkPathEffect.h>
#include <include/core/SkPoint.h>
#include <include/effects/Sk1DPathEffect.h>
#include <include/effects/SkRuntimeEffect.h>
#include <modules/skparagraph/include/Paragraph.h>
#include <modules/skparagraph/include/ParagraphBuilder.h>
#include <modules/skparagraph/include/ParagraphStyle.h>

#include "../CustomBlendModes.h"
#include "api/JsiSkFont.h"
#include "api/JsiSkImage.h"
#include "api/JsiSkImageFilter.h"
#include "api/JsiSkMatrix.h"
#include "api/JsiSkPaint.h"
#include "api/JsiSkParagraph.h"
#include "api/JsiSkPicture.h"
#include "api/JsiSkPoint.h"
#include "api/JsiSkRSXform.h"
#include "api/JsiSkRuntimeEffect.h"
#include "api/JsiSkSVG.h"
#include "api/JsiSkSkottie.h"
#include "api/JsiSkTextBlob.h"
#include "api/third_party/CSSColorParser.h"

#include "DataTypes.h"
#include "PropTypes.h"
#include "RNRecordingBuilder.h"
#include "ValueStore.h"
#include "Values.h"

#include <jsi/jsi.h>

namespace RNSkia {

// Property value getter declarations
template <typename T>
T getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value);

/**
 * Converts the value read from a shared value and writes it into the cell of
 * a value block: the words of a numeric value, a new object bound to the slot
 * otherwise. A plain function per value type, so that binding a property
 * takes a table entry and an update creates no closure.
 */
using ValueWriter = bool (*)(jsi::Runtime &runtime, const jsi::Value &value,
                             ValueBlock &values, int32_t cell, bool isWritten);

/**
 * Whether two values of a type can be compared: with ==, where the type and,
 * for a container, its elements have one (the == of a container is declared
 * whatever its elements are).
 */
template <typename T>
concept HasEquality = requires(const T &a, const T &b) {
  { a == b } -> std::convertible_to<bool>;
};
template <typename T>
struct IsComparable : std::bool_constant<HasEquality<T>> {};
template <typename T> struct IsComparable<std::vector<T>> : IsComparable<T> {};
template <typename T>
struct IsComparable<std::optional<T>> : IsComparable<T> {};
template <typename... T>
struct IsComparable<std::variant<T...>> : std::conjunction<IsComparable<T>...> {
};

/** Whether a value changed; true for the types that cannot tell. */
template <typename T> bool differs(const T &previous, const T &next) {
  if constexpr (IsComparable<T>::value) {
    return !(previous == next);
  } else {
    return true;
  }
}

template <typename T> struct OptionalOf {
  static constexpr bool value = false;
};
template <typename T> struct OptionalOf<std::optional<T>> {
  static constexpr bool value = true;
  using Inner = T;
};

/**
 * The value of a shared value for a property of type T. A property that may
 * be unset is unset by null or undefined, and any other value must be valid:
 * a recorded prop that cannot be read is dropped (makeOptionalPropertyValue),
 * but an update that cannot be read must fail, so that the property keeps
 * its last valid value (see readSharedValue).
 */
template <typename T>
T readAnimatedValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if constexpr (OptionalOf<T>::value) {
    if (value.isNull() || value.isUndefined()) {
      return std::nullopt;
    }
    return getPropertyValue<typename OptionalOf<T>::Inner>(runtime, value);
  } else {
    return getPropertyValue<T>(runtime, value);
  }
}

/**
 * Returns whether the value written differs from the one the cell held, for
 * what a command derived from the previous one (see Command::derive).
 * `isWritten` tells whether it held one.
 */
template <typename T>
bool writeValue(jsi::Runtime &runtime, const jsi::Value &value,
                ValueBlock &values, int32_t cell, bool isWritten) {
  if constexpr (Prop<T>::kNumeric) {
    const T converted = readAnimatedValue<T>(runtime, value);
    const bool changed =
        !isWritten || differs(values.template read<T>(cell), converted);
    values.write(cell, converted);
    return changed;
  } else {
    auto converted =
        std::make_shared<const T>(readAnimatedValue<T>(runtime, value));
    const T *previous = values.template object<T>(cell);
    const bool changed = previous == nullptr || differs(*previous, *converted);
    values.bind(cell, std::move(converted));
    return changed;
  }
}

/**
 * The IDs a value store knows shared values by. A shared value is told by
 * its identity, for which JSI has no hash: a WeakMap of the runtime, which
 * JS makes and passes to each recorder (see Container.native.ts), holds the
 * ID of every shared value seen, for as long as the shared value lives.
 */
class SharedValueIDs {
public:
  explicit SharedValueIDs(jsi::Runtime &runtime)
      : SharedValueIDs(runtime, runtime.global()
                                    .getPropertyAsFunction(runtime, "WeakMap")
                                    .callAsConstructor(runtime)
                                    .asObject(runtime)) {}

  SharedValueIDs(jsi::Runtime &runtime, jsi::Object map)
      : _map(std::move(map)), _get(_map.getPropertyAsFunction(runtime, "get")),
        _set(_map.getPropertyAsFunction(runtime, "set")) {}

  ValueStore::ValueID idOf(jsi::Runtime &runtime,
                           const jsi::Object &sharedValue) {
    const auto known = _get.callWithThis(runtime, _map, sharedValue);
    if (known.isNumber()) {
      return static_cast<ValueStore::ValueID>(known.asNumber());
    }
    const auto id = ValueStore::nextValueID();
    _set.callWithThis(runtime, _map, sharedValue, static_cast<double>(id));
    return id;
  }

private:
  jsi::Object _map;
  jsi::Function _get;
  jsi::Function _set;
};

/**
 * The shared values a recording reads, in the order they are first seen while
 * recording.
 *
 * They are objects of the recording runtime, which the recording itself does
 * not hold: it lives on in the view, on other threads, without them. They go
 * with the JS handle on the recorder, then with the one on the display list,
 * and only until the display list is presented or played (see
 * JSICanvasStore::present). JS thread only.
 */
class SharedValues {
public:
  /** The IDs shared by the recordings of a canvas. Before recording. */
  void setIDs(SharedValueIDs ids) { _ids.emplace(std::move(ids)); }

  ValueStore::ValueID add(jsi::Runtime &runtime,
                          const jsi::Object &sharedValue) {
    if (!_ids) {
      _ids.emplace(runtime);
    }
    const auto id = _ids->idOf(runtime, sharedValue);
    if (_seen.insert(id).second) {
      _values.push_back(jsi::Value(runtime, sharedValue).getObject(runtime));
      _valueIDs.push_back(id);
    }
    return id;
  }

  /**
   * The shared values with these IDs, in this order; this lets go of them.
   * Those that only nodes of the last recording read are among `known`, the
   * shared values of that one.
   */
  jsi::Array take(jsi::Runtime &runtime,
                  const std::vector<ValueStore::ValueID> &order,
                  const jsi::Array *known) {
    std::unordered_map<ValueStore::ValueID, jsi::Value> values;
    for (size_t i = 0; i < _values.size(); i++) {
      values.emplace(_valueIDs[i], jsi::Value(runtime, _values[i]));
    }
    if (values.size() < order.size() && known != nullptr && _ids) {
      const auto size = known->size(runtime);
      for (size_t i = 0; i < size; i++) {
        auto value = known->getValueAtIndex(runtime, i);
        const auto id = _ids->idOf(runtime, value.asObject(runtime));
        values.emplace(id, std::move(value));
      }
    }
    auto array = jsi::Array(runtime, order.size());
    for (size_t i = 0; i < order.size(); i++) {
      const auto found = values.find(order[i]);
      if (found == values.end()) {
        throw std::runtime_error(
            "A shared value of an inserted node is not known");
      }
      array.setValueAtIndex(runtime, i, found->second);
    }
    release();
    return array;
  }

  /** Lets go of the shared values without reading them. */
  void release() {
    _values.clear();
    _valueIDs.clear();
    _seen.clear();
    _ids.reset();
  }

  /** Those held, and their IDs, in the same order. */
  const std::vector<jsi::Object> &values() const { return _values; }
  const std::vector<ValueStore::ValueID> &valueIDs() const { return _valueIDs; }

private:
  std::optional<SharedValueIDs> _ids;
  std::vector<jsi::Object> _values;
  std::vector<ValueStore::ValueID> _valueIDs;
  std::unordered_set<ValueStore::ValueID> _seen;
};

/**
 * Binds properties to the shared values that drive them while recording.
 *
 * It only takes cells in the value store; no value is read. On the recording
 * (JS) runtime, reading a Reanimated 4 shared value is a blocking round trip
 * to the UI thread, and reading a picture held by one wraps it for this
 * runtime: the values are read where they live, by the mapper (see
 * Container.native.ts), or once on the JS thread for a recording played there
 * (see readSharedValues).
 */
class Variables {
public:
  explicit Variables(RecordingBuilder &builder) : _builder(builder) {}

  /**
   * Makes `sharedValue` (or the key of it a selector reads) drive `prop`.
   * Adds where its version is to `versions` (see Command::versionCells).
   */
  template <typename T>
  void bind(jsi::Runtime &runtime, const jsi::Object &sharedValue,
            Prop<T> &prop, std::vector<int32_t> &versions,
            const std::string *key = nullptr) {
    const auto id = sharedValues.add(runtime, sharedValue);
    const ValueWriter writer = &writeValue<T>;
    const auto &cell = _builder.animate(
        prop, id, reinterpret_cast<ValueStore::CellType>(writer), key);
    versions.push_back(cell.version);
  }

  RecordingBuilder &builder() { return _builder; }

  SharedValues sharedValues;

private:
  RecordingBuilder &_builder;
};

/**
 * Reads one shared value, once, and writes it to its cells, those of the
 * value at `index` in `read`. A cell the value is not valid for is left as it
 * was; the others are still written.
 */
inline void readSharedValue(jsi::Runtime &runtime,
                            const jsi::Object &sharedValue,
                            ValueStore::Read &read, size_t index) {
  auto entries = read.entries(index);
  jsi::Value value;
  try {
    value = sharedValue.getProperty(runtime, "value");
  } catch (const std::exception &failure) {
    for (auto &entry : entries) {
      read.onFailed(entry, failure.what());
    }
    return;
  }
  for (auto &entry : entries) {
    const auto &cell = *entry.cell;
    const auto write = [&](const jsi::Value &written) {
      const auto writer = reinterpret_cast<ValueWriter>(cell.type);
      read.onRead(entry, writer(runtime, written, read.block(), cell.cell,
                                read.isWritten(entry)));
    };
    try {
      if (!cell.key) {
        write(value);
        continue;
      }
      // A selector reads one key of the object the shared value holds, and
      // writes nothing while the object does not have a value for it.
      if (!value.isObject()) {
        read.onMissing(entry);
        continue;
      }
      auto object = value.asObject(runtime);
      if (!object.hasProperty(runtime, cell.key->c_str())) {
        read.onMissing(entry);
        continue;
      }
      auto selected = object.getProperty(runtime, cell.key->c_str());
      if (selected.isUndefined() || selected.isNull() ||
          (selected.isObject() &&
           selected.asObject(runtime).isFunction(runtime))) {
        read.onMissing(entry);
        continue;
      }
      write(selected);
    } catch (const std::exception &failure) {
      read.onFailed(entry, failure.what());
    }
  }
}

struct UpdateResult {
  /** Whether the reader is one of the store. */
  bool isKnown;
  /** The error to report, once (see ValueStore::Read::publish). */
  std::optional<std::string> error;
};

/**
 * Reads the current value of each shared value of a reader, passed in its
 * order, on the calling runtime, and publishes them in one step. The replays
 * that start from there on (on whichever thread replays) draw with them: the
 * caller never waits for a replay.
 */
inline UpdateResult readUpdates(jsi::Runtime &runtime,
                                const std::shared_ptr<ValueStore> &store,
                                double readerId, const jsi::Array &values) {
  ValueStore::Read read(store, readerId);
  if (!read.isKnown()) {
    return {false, std::nullopt};
  }
  const auto count = std::min(read.size(), values.size(runtime));
  for (size_t i = 0; i < count; i++) {
    readSharedValue(
        runtime, values.getValueAtIndex(runtime, i).asObject(runtime), read, i);
  }
  return {true, read.publish()};
}

/**
 * Reads the shared values still held, on the recording runtime. For a
 * recording played on the JS thread, which no mapper updates: on Reanimated 4,
 * each read is a blocking round trip to the UI thread, so a view's recording
 * gets its values from the mapper instead. Errors as readUpdates().
 */
inline std::optional<std::string>
readSharedValues(jsi::Runtime &runtime,
                 const std::shared_ptr<ValueStore> &store,
                 const SharedValues &sharedValues) {
  const auto &values = sharedValues.values();
  if (values.empty()) {
    return std::nullopt;
  }
  ValueStore::Read read(store, sharedValues.valueIDs());
  for (size_t i = 0; i < values.size(); i++) {
    readSharedValue(runtime, values[i], read, i);
  }
  return read.publish();
}

inline bool isSharedValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return value.isObject() &&
         value.asObject(runtime).hasProperty(runtime,
                                             "_isReanimatedSharedValue") &&
         value.asObject(runtime)
             .getProperty(runtime, "_isReanimatedSharedValue")
             .isBool() &&
         value.asObject(runtime)
                 .getProperty(runtime, "_isReanimatedSharedValue")
                 .asBool() == true;
}

/**
 * Whether a property is a selector ({__sv, __key}): one key of a shared value
 * that holds an object. Fills in the shared value and the key when it is.
 */
inline bool isSelector(jsi::Runtime &runtime, const jsi::Value &prop,
                       std::optional<jsi::Object> &sharedValue,
                       std::string &key) {
  if (!prop.isObject()) {
    return false;
  }
  auto wrapper = prop.asObject(runtime);
  if (!wrapper.hasProperty(runtime, "__sv") ||
      !wrapper.hasProperty(runtime, "__key")) {
    return false;
  }
  auto svVal = wrapper.getProperty(runtime, "__sv");
  auto keyVal = wrapper.getProperty(runtime, "__key");
  if (!isSharedValue(runtime, svVal) || !keyVal.isString()) {
    return false;
  }
  sharedValue = svVal.asObject(runtime);
  key = keyVal.asString(runtime).utf8(runtime);
  return true;
}

/** The Skia objects that JS can change, which recording copies. */
template <typename Wrapper>
bool addSourceOf(jsi::Runtime &runtime, const jsi::Value &value,
                 RecordingBuilder &builder) {
  const auto wrapper = tryGetJsiObject<Wrapper>(runtime, value);
  if (wrapper == nullptr) {
    return false;
  }
  const auto object = wrapper->getObject();
  // Once JS let go of the object nothing can change it.
  builder.addSource([source = std::weak_ptr(object), recorded = *object]() {
    const auto current = source.lock();
    if (current == nullptr) {
      return true;
    }
    if constexpr (requires { recorded == *current; }) {
      return recorded == *current;
    } else {
      static_assert(
          std::is_same_v<std::decay_t<decltype(recorded)>, SkRSXform>);
      return recorded.fSCos == current->fSCos &&
             recorded.fSSin == current->fSSin && recorded.fTx == current->fTx &&
             recorded.fTy == current->fTy;
    }
  });
  return true;
}

template <typename T, typename... Types>
concept IsOneOf = (std::same_as<T, Types> || ...);

/** The types of properties that take a rect, or something made of one. */
template <typename T>
concept TakesRect =
    IsOneOf<T, SkRect, SkRRect, std::variant<SkRect, SkRRect>, ClipDef>;

/** The types of the properties of an atlas, one object per sprite. */
template <typename T>
concept TakesSprites = IsOneOf<T, std::vector<SkRSXform>, std::vector<SkRect>>;

/**
 * Adds what the value of a property was copied from, when JS can change it
 * later: the node is then recorded again, although its props are the same
 * (see NodeStore::find). By the type of the property, so that the others cost
 * nothing.
 */
template <typename T>
void addSources(jsi::Runtime &runtime, const jsi::Value &value,
                RecordingBuilder &builder) {
  if constexpr (OptionalOf<T>::value) {
    addSources<typename OptionalOf<T>::Inner>(runtime, value, builder);
  } else if constexpr (IsOneOf<T, SkPaint, Layer>) {
    addSourceOf<JsiSkPaint>(runtime, value, builder);
  } else if constexpr (std::is_same_v<T, SkFont>) {
    addSourceOf<JsiSkFont>(runtime, value, builder);
  } else if constexpr (std::is_same_v<T, SkMatrix>) {
    addSourceOf<JsiSkMatrix>(runtime, value, builder);
  } else if constexpr (std::is_same_v<T, SkRSXform>) {
    addSourceOf<JsiSkRSXform>(runtime, value, builder);
  } else if constexpr (TakesRect<T>) {
    if (!addSourceOf<JsiSkRect>(runtime, value, builder) && value.isObject()) {
      // A rounded rect made in JS: {rect, rx, ry}.
      const auto object = value.asObject(runtime);
      if (object.hasProperty(runtime, "rect")) {
        addSourceOf<JsiSkRect>(runtime, object.getProperty(runtime, "rect"),
                               builder);
      }
    }
  } else if constexpr (TakesSprites<T>) {
    if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
      const auto array = value.asObject(runtime).asArray(runtime);
      const auto size = array.size(runtime);
      for (size_t i = 0; i < size; i++) {
        addSources<typename T::value_type>(
            runtime, array.getValueAtIndex(runtime, i), builder);
      }
    }
  }
}

/**
 * Records a property: its value, converted here, or, for a shared value (or
 * a selector of one), the cell of the value store that its value is read
 * from at replay. No shared value is read here (see Variables).
 */
template <typename T>
void convertProperty(jsi::Runtime &runtime, const jsi::Object &object,
                     const char *propertyName, Prop<T> &target,
                     Variables &variables, std::vector<int32_t> &versions) {
  if (!object.hasProperty(runtime, propertyName)) {
    return;
  }
  auto prop = object.getProperty(runtime, propertyName);
  std::optional<jsi::Object> selected;
  std::string key;
  if (isSelector(runtime, prop, selected, key)) {
    variables.bind(runtime, *selected, target, versions, &key);
    return;
  }
  if (isSharedValue(runtime, prop)) {
    variables.bind(runtime, prop.asObject(runtime), target, versions);
    return;
  }
  target = getPropertyValue<T>(runtime, prop);
  addSources<T>(runtime, prop, variables.builder());
}

/**
 * Reads the properties of a command from the props object of its node: what
 * a command's props call for each of their properties (see read() in the
 * props of the commands).
 */
class JsiPropsReader {
public:
  JsiPropsReader(jsi::Runtime &runtime, const jsi::Object &props,
                 Variables &variables)
      : _runtime(runtime), _props(props), _variables(variables) {}

  template <typename T> void operator()(const char *name, Prop<T> &prop) {
    convertProperty(_runtime, _props, name, prop, _variables, _versions);
  }

  /** The versions of the properties read (see Command::versionCells). */
  std::vector<int32_t> takeVersions() { return std::move(_versions); }

private:
  jsi::Runtime &_runtime;
  const jsi::Object &_props;
  Variables &_variables;
  std::vector<int32_t> _versions;
};

// Base property value getter implementations
template <>
inline float getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isNumber()) {
    return static_cast<float>(value.asNumber());
  }
  throw std::runtime_error("Invalid float prop value received");
}

template <>
inline int getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isNumber()) {
    return static_cast<int>(value.asNumber());
  }
  throw std::runtime_error("Invalid int prop value received");
}

template <>
inline std::string getPropertyValue(jsi::Runtime &runtime,
                                    const jsi::Value &value) {
  if (value.isString()) {
    return value.asString(runtime).utf8(runtime);
  }
  throw std::runtime_error("Invalid string prop value received");
}

template <>
inline SkPoint getPropertyValue(jsi::Runtime &runtime,
                                const jsi::Value &value) {
  if (value.isObject()) {
    auto x = value.asObject(runtime).getProperty(runtime, "x").asNumber();
    auto y = value.asObject(runtime).getProperty(runtime, "y").asNumber();
    return SkPoint::Make(x, y);
  }
  throw std::runtime_error("Invalid prop value for SkPoint received");
}

template <>
inline SkColor getPropertyValue(jsi::Runtime &runtime,
                                const jsi::Value &value) {
  if (value.isNumber()) {
    return static_cast<SkColor>(value.asNumber());
  } else if (value.isString()) {
    auto text = value.asString(runtime).utf8(runtime);
    auto color = CSSColorParser::parse(text);
    if (color.a == -1.0f) {
      return SK_ColorBLACK;
    }
    return SkColorSetARGB(color.a * 255, color.r, color.g, color.b);
  } else if (value.isObject()) {
    const auto &object = value.asObject(runtime);
    if (object.isArray(runtime)) {
      auto array = object.asArray(runtime);
      auto r = array.getValueAtIndex(runtime, 0).asNumber();
      auto g = array.getValueAtIndex(runtime, 1).asNumber();
      auto b = array.getValueAtIndex(runtime, 2).asNumber();
      auto a = array.getValueAtIndex(runtime, 3).asNumber();
      return SkColorSetARGB(a * 255, r * 255, g * 255, b * 255);
    }

    // Check for properties "0", "1", "2", "3" (even if not an array)
    auto prop0 = jsi::PropNameID::forAscii(runtime, "0");
    auto prop1 = jsi::PropNameID::forAscii(runtime, "1");
    auto prop2 = jsi::PropNameID::forAscii(runtime, "2");
    auto prop3 = jsi::PropNameID::forAscii(runtime, "3");
    if (object.hasProperty(runtime, prop0) &&
        object.hasProperty(runtime, prop1) &&
        object.hasProperty(runtime, prop2) &&
        object.hasProperty(runtime, prop3)) {
      auto r = object.getProperty(runtime, prop0).asNumber();
      auto g = object.getProperty(runtime, prop1).asNumber();
      auto b = object.getProperty(runtime, prop2).asNumber();
      auto a = object.getProperty(runtime, prop3).asNumber();
      return SkColorSetARGB(a * 255, r * 255, g * 255, b * 255);
    }
    jsi::ArrayBuffer buffer =
        object
            .getProperty(runtime, jsi::PropNameID::forAscii(runtime, "buffer"))
            .asObject(runtime)
            .getArrayBuffer(runtime);
    auto bfrPtr = reinterpret_cast<float *>(buffer.data(runtime));
    if (bfrPtr[0] > 1 || bfrPtr[1] > 1 || bfrPtr[2] > 1 || bfrPtr[3] > 1) {
      return SK_ColorBLACK;
    }
    return SkColorSetARGB(bfrPtr[3] * 255, bfrPtr[0] * 255, bfrPtr[1] * 255,
                          bfrPtr[2] * 255);
  }
  throw std::runtime_error("Invalid prop value for SkColor received");
}

template <>
inline std::vector<SkColor> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  std::vector<SkColor> result;
  if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
    auto array = value.asObject(runtime).asArray(runtime);
    size_t size = array.size(runtime);
    result.reserve(size);

    for (size_t i = 0; i < size; i++) {
      result.push_back(getPropertyValue<SkColor>(
          runtime, array.getValueAtIndex(runtime, i)));
    }
  }
  return result;
}

template <>
inline SkTileMode getPropertyValue(jsi::Runtime &runtime,
                                   const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "clamp") {
      return SkTileMode::kClamp;
    } else if (value == "repeat") {
      return SkTileMode::kRepeat;
    } else if (value == "mirror") {
      return SkTileMode::kMirror;
    } else if (value == "decal") {
      return SkTileMode::kDecal;
    }
  }
  throw std::runtime_error("Invalid value for SkTileMode received");
}

template <>
inline SkColorChannel getPropertyValue(jsi::Runtime &runtime,
                                       const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "r") {
      return SkColorChannel::kR;
    } else if (value == "b") {
      return SkColorChannel::kB;
    } else if (value == "g") {
      return SkColorChannel::kG;
    } else if (value == "a") {
      return SkColorChannel::kA;
    }
  }
  throw std::runtime_error("Invalid value for SkTileMode received");
}

template <>
inline SkVertices::VertexMode getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "triangles") {
      return SkVertices::VertexMode::kTriangles_VertexMode;
    } else if (value == "triangleStrip") {
      return SkVertices::VertexMode::kTriangleStrip_VertexMode;
    } else if (value == "triangleFan") {
      return SkVertices::VertexMode::kTriangleFan_VertexMode;
    }
  }
  throw std::runtime_error("Invalid value for VertexMode received");
}

template <>
inline SkM44 getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isObject()) {
    auto object = value.asObject(runtime);
    // Get array of property names
    auto array = object.asArray(runtime);
    auto size = array.size(runtime);
    SkM44 m4;
    for (int i = 0; i < size; i++) {
      auto value = array.getValueAtIndex(runtime, i).asObject(runtime);
      auto propNames = value.getPropertyNames(runtime);
      if (propNames.size(runtime) == 0) {
        throw std::runtime_error(
            "Empty value in transform. Expected translateX, translateY, "
            "scale, "
            "scaleX, scaleY, skewX, skewY, rotate or rotateZ.");
      }
      auto key =
          propNames.getValueAtIndex(runtime, 0).asString(runtime).utf8(runtime);
      if (key == "translateX") {
        auto x = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preTranslate(x, 0, 0);
      } else if (key == "translateY") {
        auto y = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preTranslate(0, y, 0);
      } else if (key == "translateZ") {
        auto z = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preTranslate(0, 0, z);
      } else if (key == "translate") {
        auto arr = value.getProperty(runtime, key.c_str())
                       .asObject(runtime)
                       .asArray(runtime);
        double x = 0, y = 0, z = 0;
        for (int i = 0; i < arr.size(runtime); i++) {
          if (i == 0) {
            x = arr.getValueAtIndex(runtime, i).asNumber();
          } else if (i == 1) {
            y = arr.getValueAtIndex(runtime, i).asNumber();
          } else if (i == 2) {
            z = arr.getValueAtIndex(runtime, i).asNumber();
          }
        }
        m4.preTranslate(x, y, z);
      } else if (key == "scale") {
        auto s = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preScale(s, s);
      } else if (key == "scaleX") {
        auto s = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preScale(s, 1);
      } else if (key == "scaleY") {
        auto s = value.getProperty(runtime, key.c_str()).asNumber();
        m4.preScale(1, s);
      } else if (key == "skewX") {
        auto angle = value.getProperty(runtime, key.c_str()).asNumber();
        // The SkM44 constructor takes its arguments in row-major reading
        // order, so the shear factor of a horizontal skew belongs in row 0,
        // where it scales y into x.
        SkM44 skewX(1, std::tan(angle), 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0,
                    1);
        m4.preConcat(skewX);

      } else if (key == "skewY") {
        auto angle = value.getProperty(runtime, key.c_str()).asNumber();
        SkM44 skewY(1, 0, 0, 0, std::tan(angle), 1, 0, 0, 0, 0, 1, 0, 0, 0, 0,
                    1);
        m4.preConcat(skewY);
      } else if (key == "rotate" || key == "rotateZ") {
        auto angle = value.getProperty(runtime, key.c_str()).asNumber();
        SkM44 rotate;
        rotate.setRotateUnit({0, 0, 1}, angle);
        m4.preConcat(rotate);
      } else if (key == "rotateY") {
        auto angle = value.getProperty(runtime, key.c_str()).asNumber();
        SkM44 rotate;
        rotate.setRotateUnit({0, 1, 0}, angle);
        m4.preConcat(rotate);
      } else if (key == "rotateX") {
        auto angle = value.getProperty(runtime, key.c_str()).asNumber();
        SkM44 rotate;
        rotate.setRotateUnit({1, 0, 0}, angle);
        m4.preConcat(rotate);
      } else if (key == "perspective") {
        auto p = value.getProperty(runtime, key.c_str()).asNumber();
        SkM44 perspective(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -1 / p, 1);
        m4.preConcat(perspective);
      } else if (key == "matrix") {
        auto arr = value.getProperty(runtime, key.c_str())
                       .asObject(runtime)
                       .asArray(runtime);
        SkM44 m44;
        for (size_t i = 0; i < arr.size(runtime); ++i) {
          auto obj = arr.getValueAtIndex(runtime, i);
          m44.setRC(i / 4, i % 4, obj.asNumber());
        }
        m4.preConcat(m44);
      } else {
        throw std::runtime_error(
            "Unknown key in transform. Expected translateX, translateY, "
            "scale, "
            "scaleX, scaleY, skewX, skewY, rotate or rotateZ - got " +
            std::string(key) + ".");
      }
    }
    return m4;
  }
  throw std::runtime_error("Invalid prop value for SkM44 received");
}

template <>
inline SkSamplingOptions getPropertyValue(jsi::Runtime &runtime,
                                          const jsi::Value &value) {
  if (value.isObject()) {
    SkSamplingOptions samplingOptions(SkFilterMode::kLinear);
    auto object = value.asObject(runtime);
    if (object.hasProperty(runtime, "B") && object.hasProperty(runtime, "C")) {
      auto B = static_cast<float>(object.getProperty(runtime, "B").asNumber());
      auto C = static_cast<float>(object.getProperty(runtime, "C").asNumber());
      samplingOptions = SkSamplingOptions({B, C});
    } else if (object.hasProperty(runtime, "filter")) {
      auto filter = static_cast<SkFilterMode>(
          object.getProperty(runtime, "filter").asNumber());
      if (object.hasProperty(runtime, "mipmap")) {
        auto mipmap = static_cast<SkMipmapMode>(
            object.getProperty(runtime, "mipmap").asNumber());
        samplingOptions = SkSamplingOptions(filter, mipmap);
      } else {
        samplingOptions = SkSamplingOptions(filter);
      }
    }
    return samplingOptions;
  }

  throw std::runtime_error("Invalid prop value for SkSamplingOptions received");
}

template <>
inline SkFont getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isObject()) {
    auto font = getJsiObject<JsiSkFont>(runtime, value)->getObject();
    return SkFont(*font);
  }
  throw std::runtime_error("Invalid prop value for SkFont received");
}

template <>
inline GlyphData getPropertyValue(jsi::Runtime &runtime,
                                  const jsi::Value &value) {
  GlyphData result;
  if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
    auto array = value.asObject(runtime).asArray(runtime);
    size_t size = array.size(runtime);
    result.glyphIds.reserve(size);
    result.positions.reserve(size);

    for (size_t i = 0; i < size; i++) {
      auto glyph = array.getValueAtIndex(runtime, i).asObject(runtime);
      // Get the glyph id
      result.glyphIds.push_back(
          static_cast<SkGlyphID>(glyph.getProperty(runtime, "id").asNumber()));
      // Get the position
      result.positions.push_back(
          processPoint(runtime, glyph.getProperty(runtime, "pos")));
    }
    return result;
  }
  throw std::runtime_error("Invalid prop value for GlyphData received");
}

template <>
inline SkRSXform getPropertyValue(jsi::Runtime &runtime,
                                  const jsi::Value &value) {
  if (value.isObject()) {
    auto form = getJsiObject<JsiSkRSXform>(runtime, value)->getObject();
    return SkRSXform::Make(form->fSCos, form->fSSin, form->fTx, form->fTy);
  }
  throw std::runtime_error("Invalid prop value for SkRSXform received");
}

template <>
inline sk_sp<SkSVGDOM> getPropertyValue(jsi::Runtime &runtime,
                                        const jsi::Value &value) {
  auto ptr = tryGetJsiObject<JsiSkSVG>(runtime, value);
  if (ptr != nullptr) {
    return ptr->getObject();
  }
  if (value.isNull()) {
    return nullptr;
  }
  throw std::runtime_error(
      "Expected SkSvgDom object or null for the svg property.");
}

template <>
inline sk_sp<skottie::Animation> getPropertyValue(jsi::Runtime &runtime,
                                                  const jsi::Value &value) {
  auto ptr = tryGetJsiObject<JsiSkSkottie>(runtime, value);
  if (ptr != nullptr) {
    return ptr->getObject()->_animation;
  }
  if (value.isNull()) {
    return nullptr;
  }
  throw std::runtime_error(
      "Expected JsiSkSkottie object or null for the svg property.");
}

template <>
inline sk_sp<SkImageFilter> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  auto ptr = tryGetJsiObject<JsiSkImageFilter>(runtime, value);
  if (ptr != nullptr) {
    return ptr->getObject();
  }
  if (value.isNull()) {
    return nullptr;
  }
  throw std::runtime_error(
      "Expected JsiSkImageFilter object or null for the imageFilter property.");
}

template <>
inline sk_sp<SkPicture> getPropertyValue(jsi::Runtime &runtime,
                                         const jsi::Value &value) {
  if (value.isObject()) {
    auto picture = getJsiObject<JsiSkPicture>(runtime, value)->getObject();
    return picture;
  }
  throw std::runtime_error("Invalid prop value for SkTextBlob received");
}

template <>
inline SkPaint getPropertyValue(jsi::Runtime &runtime,
                                const jsi::Value &value) {
  if (value.isObject()) {
    auto paint = getJsiObject<JsiSkPaint>(runtime, value)->getObject();
    return SkPaint(*paint);
  }
  throw std::runtime_error("Invalid prop value for SkPaint received");
}

template <>
inline std::shared_ptr<para::Paragraph>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  // The paragraph itself rather than its JS wrapper: the recording keeps it
  // alive like any other resource, whatever becomes of the wrapper. Nothing
  // to draw for a value that is not a paragraph.
  auto wrapper = tryGetJsiObject<JsiSkParagraph>(runtime, value);
  return wrapper != nullptr ? wrapper->getObject() : nullptr;
}

template <>
inline sk_sp<SkTextBlob> getPropertyValue(jsi::Runtime &runtime,
                                          const jsi::Value &value) {
  if (value.isObject()) {
    auto blob = getJsiObject<JsiSkTextBlob>(runtime, value)->getObject();
    return blob;
  }
  throw std::runtime_error("Invalid prop value for SkTextBlob received");
}

template <>
inline sk_sp<SkRuntimeEffect> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  if (value.isObject()) {
    auto effect = getJsiObject<JsiSkRuntimeEffect>(runtime, value)->getObject();
    return effect;
  }
  throw std::runtime_error("Invalid prop value for SkRuntimeEffect received");
}

template <>
inline sk_sp<SkImage> getPropertyValue(jsi::Runtime &runtime,
                                       const jsi::Value &value) {

  if (value.isObject()) {
    auto effect = getJsiObject<JsiSkImage>(runtime, value)->getObject();
    return effect;
  } else if (value.isNull()) {
    return nullptr;
  }
  throw std::runtime_error("Invalid prop value for SkImage received");
}

template <>
inline SkMatrix getPropertyValue(jsi::Runtime &runtime,
                                 const jsi::Value &value) {
  if (value.isObject()) {
    auto ptr = tryGetJsiObject<JsiSkMatrix>(runtime, value);
    if (ptr != nullptr) {
      auto matrix = ptr->getObject().get();
      return SkMatrix(*matrix);
    } else {
      return JsiSkMatrix::getMatrix(runtime, value);
    }
  }
  throw std::runtime_error("Invalid prop value for SkMatrix received");
}

template <>
inline Radius getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isObject()) {
    auto object = value.asObject(runtime);
    auto rX = static_cast<float>(object.getProperty(runtime, "x").asNumber());
    auto rY = static_cast<float>(object.getProperty(runtime, "y").asNumber());
    return {rX, rY};
  } else if (value.isNumber()) {
    auto r = static_cast<float>(value.asNumber());
    return {r, r};
  }
  throw std::runtime_error("Invalid prop value for Radius received");
}

template <>
inline SkCanvas::PointMode getPropertyValue(jsi::Runtime &runtime,
                                            const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "points") {
      return SkCanvas::PointMode::kPoints_PointMode;
    } else if (value == "lines") {
      return SkCanvas::PointMode::kLines_PointMode;
    } else if (value == "polygon") {
      return SkCanvas::PointMode::kPolygon_PointMode;
    }
  }
  throw std::runtime_error(
      "Invalid prop value for SkCanvas::PointMode received");
}

template <>
inline SkPaint::Style getPropertyValue(jsi::Runtime &runtime,
                                       const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "fill") {
      return SkPaint::kFill_Style;
    } else if (value == "stroke") {
      return SkPaint::kStroke_Style;
    }
  }
  throw std::runtime_error("Invalid prop value for SkPaint::Style received");
}

template <>
inline SkPaint::Join getPropertyValue(jsi::Runtime &runtime,
                                      const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "miter") {
      return SkPaint::kMiter_Join;
    } else if (value == "round") {
      return SkPaint::kRound_Join;
    } else if (value == "bevel") {
      return SkPaint::kBevel_Join;
    }
  }
  throw std::runtime_error("Invalid prop value for SkPaint::Join received");
}

template <>
inline SkPaint::Cap getPropertyValue(jsi::Runtime &runtime,
                                     const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "butt") {
      return SkPaint::kButt_Cap;
    } else if (value == "round") {
      return SkPaint::kRound_Cap;
    } else if (value == "square") {
      return SkPaint::kSquare_Cap;
    }
  }
  throw std::runtime_error("Invalid prop value for SkPaint::Cap received");
}

template <>
inline SkPath1DPathEffect::Style getPropertyValue(jsi::Runtime &runtime,
                                                  const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "translate") {
      return SkPath1DPathEffect::Style::kTranslate_Style;
    } else if (value == "rotate") {
      return SkPath1DPathEffect::Style::kRotate_Style;
    } else if (value == "morph") {
      return SkPath1DPathEffect::Style::kMorph_Style;
    }
  }
  throw std::runtime_error("Invalid prop value for Path1DEffectStyle received");
}

template <>
inline BlendModeValue getPropertyValue(jsi::Runtime &runtime,
                                       const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "clear") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kClear));
    } else if (value == "src") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSrc));
    } else if (value == "dst") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDst));
    } else if (value == "srcOver") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSrcOver));
    } else if (value == "dstOver") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDstOver));
    } else if (value == "srcIn") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSrcIn));
    } else if (value == "dstIn") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDstIn));
    } else if (value == "srcOut") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSrcOut));
    } else if (value == "dstOut") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDstOut));
    } else if (value == "srcATop") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSrcATop));
    } else if (value == "dstATop") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDstATop));
    } else if (value == "xor") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kXor));
    } else if (value == "plus") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kPlus));
    } else if (value == "modulate") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kModulate));
    } else if (value == "screen") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kScreen));
    } else if (value == "overlay") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kOverlay));
    } else if (value == "darken") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDarken));
    } else if (value == "lighten") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kLighten));
    } else if (value == "colorDodge") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kColorDodge));
    } else if (value == "colorBurn") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kColorBurn));
    } else if (value == "hardLight") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kHardLight));
    } else if (value == "softLight") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSoftLight));
    } else if (value == "difference") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kDifference));
    } else if (value == "exclusion") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kExclusion));
    } else if (value == "multiply") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kMultiply));
    } else if (value == "hue") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kHue));
    } else if (value == "saturation") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kSaturation));
    } else if (value == "color") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kColor));
    } else if (value == "luminosity") {
      return BlendModeValue(static_cast<int>(SkBlendMode::kLuminosity));
    } else if (value == "plusDarker") {
      return BlendModeValue(kBlendModePlusDarker);
    } else if (value == "plusLighter") {
      return BlendModeValue(kBlendModePlusLighter);
    }
  }
  throw std::runtime_error("Invalid prop value for BlendMode received");
}

// Keep SkBlendMode specialization for other usages (Shaders, ImageFilters,
// ColorFilters, Drawings)
template <>
inline SkBlendMode getPropertyValue(jsi::Runtime &runtime,
                                    const jsi::Value &val) {
  if (val.isString()) {
    auto value = val.asString(runtime).utf8(runtime);
    if (value == "clear") {
      return SkBlendMode::kClear;
    } else if (value == "src") {
      return SkBlendMode::kSrc;
    } else if (value == "dst") {
      return SkBlendMode::kDst;
    } else if (value == "srcOver") {
      return SkBlendMode::kSrcOver;
    } else if (value == "dstOver") {
      return SkBlendMode::kDstOver;
    } else if (value == "srcIn") {
      return SkBlendMode::kSrcIn;
    } else if (value == "dstIn") {
      return SkBlendMode::kDstIn;
    } else if (value == "srcOut") {
      return SkBlendMode::kSrcOut;
    } else if (value == "dstOut") {
      return SkBlendMode::kDstOut;
    } else if (value == "srcATop") {
      return SkBlendMode::kSrcATop;
    } else if (value == "dstATop") {
      return SkBlendMode::kDstATop;
    } else if (value == "xor") {
      return SkBlendMode::kXor;
    } else if (value == "plus") {
      return SkBlendMode::kPlus;
    } else if (value == "modulate") {
      return SkBlendMode::kModulate;
    } else if (value == "screen") {
      return SkBlendMode::kScreen;
    } else if (value == "overlay") {
      return SkBlendMode::kOverlay;
    } else if (value == "darken") {
      return SkBlendMode::kDarken;
    } else if (value == "lighten") {
      return SkBlendMode::kLighten;
    } else if (value == "colorDodge") {
      return SkBlendMode::kColorDodge;
    } else if (value == "colorBurn") {
      return SkBlendMode::kColorBurn;
    } else if (value == "hardLight") {
      return SkBlendMode::kHardLight;
    } else if (value == "softLight") {
      return SkBlendMode::kSoftLight;
    } else if (value == "difference") {
      return SkBlendMode::kDifference;
    } else if (value == "exclusion") {
      return SkBlendMode::kExclusion;
    } else if (value == "multiply") {
      return SkBlendMode::kMultiply;
    } else if (value == "hue") {
      return SkBlendMode::kHue;
    } else if (value == "saturation") {
      return SkBlendMode::kSaturation;
    } else if (value == "color") {
      return SkBlendMode::kColor;
    } else if (value == "luminosity") {
      return SkBlendMode::kLuminosity;
    }
  }
  throw std::runtime_error("Invalid prop value for SkBlendMode received");
}

template <>
inline Uniforms getPropertyValue(jsi::Runtime &runtime,
                                 const jsi::Value &value) {
  if (value.isObject()) {
    Uniforms result;
    auto obj = value.asObject(runtime);
    auto names = obj.getPropertyNames(runtime);

    for (size_t i = 0; i < names.length(runtime); i++) {
      std::string propName =
          names.getValueAtIndex(runtime, i).toString(runtime).utf8(runtime);
      jsi::Value propValue = obj.getProperty(runtime, propName.c_str());

      if (propValue.isNumber()) {
        result[propName] =
            std::vector<float>{static_cast<float>(propValue.asNumber())};
      } else if (propValue.isObject() &&
                 propValue.asObject(runtime).isArray(runtime)) {
        result[propName] =
            processArray(runtime, propValue.asObject(runtime).asArray(runtime));
      } else if (propValue.isObject() && isJSPoint(runtime, propValue)) {
        result[propName] = {static_cast<float>(propValue.asObject(runtime)
                                                   .getProperty(runtime, "x")
                                                   .asNumber()),
                            static_cast<float>(propValue.asObject(runtime)
                                                   .getProperty(runtime, "y")
                                                   .asNumber())};
      } else if (propValue.isObject() && isIndexable(runtime, propValue)) {
        std::vector<float> values;
        readIndexable(runtime, propValue.asObject(runtime), values);
        result[propName] = std::move(values);
      }
    }
    return result;
  }

  throw std::runtime_error("Invalid prop value for Uniforms received");
}

template <>
inline SkBlurStyle getPropertyValue(jsi::Runtime &runtime,
                                    const jsi::Value &value) {
  if (value.isString()) {
    auto valueStr = value.asString(runtime).utf8(runtime);
    if (valueStr == "normal") {
      return SkBlurStyle::kNormal_SkBlurStyle;
    } else if (valueStr == "solid") {
      return SkBlurStyle::kSolid_SkBlurStyle;
    } else if (valueStr == "outer") {
      return SkBlurStyle::kOuter_SkBlurStyle;
    } else if (valueStr == "inner") {
      return SkBlurStyle::kInner_SkBlurStyle;
    }
  }
  throw std::runtime_error("Invalid prop value for SkBlurStyle received");
}

template <>
inline SkPathFillType getPropertyValue(jsi::Runtime &runtime,
                                       const jsi::Value &value) {
  if (value.isString()) {
    auto valueStr = value.asString(runtime).utf8(runtime);
    if (valueStr == "winding") {
      return SkPathFillType::kWinding;
    } else if (valueStr == "evenOdd") {
      return SkPathFillType::kEvenOdd;
    } else if (valueStr == "inverseWinding") {
      return SkPathFillType::kInverseWinding;
    } else if (valueStr == "inverseEvenOdd") {
      return SkPathFillType::kInverseEvenOdd;
    }
  }
  throw std::runtime_error("Invalid prop value for SkPathFillType received");
}

template <>
inline StrokeOpts getPropertyValue(jsi::Runtime &runtime,
                                   const jsi::Value &value) {
  if (value.isObject()) {
    StrokeOpts opts;
    auto object = value.asObject(runtime);
    if (object.hasProperty(runtime, "width")) {
      opts.width = object.getProperty(runtime, "width").asNumber();
    }
    if (object.hasProperty(runtime, "miterLimit")) {
      opts.miter_limit = object.getProperty(runtime, "miterLimit").asNumber();
    }
    if (object.hasProperty(runtime, "precision")) {
      opts.precision = object.getProperty(runtime, "precision").asNumber();
    }
    if (object.hasProperty(runtime, "join")) {
      opts.join = getPropertyValue<SkPaint::Join>(
          runtime, object.getProperty(runtime, "join"));
    }
    if (object.hasProperty(runtime, "cap")) {
      opts.cap = getPropertyValue<SkPaint::Cap>(
          runtime, object.getProperty(runtime, "cap"));
    }
    return opts;
  }
  throw std::runtime_error("Invalid prop value for StrokeOpts received");
}

template <>
inline SkRRect getPropertyValue(jsi::Runtime &runtime,
                                const jsi::Value &value) {
  if (value.isObject()) {
    auto rect = processRRect(runtime, value);
    if (!rect) {
      throw std::runtime_error("Invalid prop value for SkRRect received");
    }
    return SkRRect(*rect);
  }
  throw std::runtime_error("Invalid prop value for SkRRect received");
}

template <>
inline SkRect getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isObject()) {
    auto rect = processRect(runtime, value);
    if (!rect) {
      throw std::runtime_error("Invalid prop value for SkRect received");
    }
    return SkRect(*rect);
  }
  throw std::runtime_error("Invalid prop value for SkRect received");
}

template <>
inline std::variant<SkRect, SkRRect> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  if (value.isObject()) {
    auto rect = processRect(runtime, value);
    if (rect) {
      return SkRect(*rect);
    }
    auto rrect = processRRect(runtime, value);
    if (rrect) {
      return SkRRect(*rrect);
    }
  }
  throw std::runtime_error("Invalid prop value for SkRect received");
}

template <>
inline SkPath getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  auto path = processPath(runtime, value);
  if (!path) {
    throw std::runtime_error("Invalid prop value for SkPath received");
  }
  return SkPath(*path);
}

template <>
inline ClipDef getPropertyValue(jsi::Runtime &runtime,
                                const jsi::Value &value) {
  auto path = processPath(runtime, value);
  if (path) {
    ClipDef def = SkPath(*path);
    return def;
  }
  auto rect = processRect(runtime, value);
  if (rect) {
    ClipDef def = SkRect(*rect);
    return def;
  }
  auto rrect = processRRect(runtime, value);
  if (rrect) {
    ClipDef def = SkRRect(*rrect);
    return def;
  }
  throw std::runtime_error("Invalid prop value for ClipDef received");
}

template <>
inline Layer getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isBool()) {
    Layer layer = value.asBool();
    return layer;
  }
  auto ptr = tryGetJsiObject<JsiSkPaint>(runtime, value);
  if (ptr != nullptr) {
    auto paint = ptr->getObject();
    Layer layer = SkPaint(*paint);
    return layer;
  }
  throw std::runtime_error("Invalid prop value for Layer received");
}

template <>
inline Patch getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
    auto array = value.asObject(runtime).asArray(runtime);
    if (array.size(runtime) != 4) {
      throw std::runtime_error("Patch must contain exactly 4 bezier handles");
    }

    // Patch requires points in the following order:
    // M tl
    // C c1 c2 br
    // C c1 c2 bl
    // C c1 c2 tl (the redundant point in the last command is removed)

    Patch result;

    result[0] = processPoint(runtime, array.getValueAtIndex(runtime, 0)
                                          .asObject(runtime)
                                          .getProperty(runtime, "pos"));
    result[1] = processPoint(runtime, array.getValueAtIndex(runtime, 0)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c2"));
    result[2] = processPoint(runtime, array.getValueAtIndex(runtime, 1)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c1"));
    result[3] = processPoint(runtime, array.getValueAtIndex(runtime, 1)
                                          .asObject(runtime)
                                          .getProperty(runtime, "pos"));
    result[4] = processPoint(runtime, array.getValueAtIndex(runtime, 1)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c2"));
    result[5] = processPoint(runtime, array.getValueAtIndex(runtime, 2)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c1"));
    result[6] = processPoint(runtime, array.getValueAtIndex(runtime, 2)
                                          .asObject(runtime)
                                          .getProperty(runtime, "pos"));
    result[7] = processPoint(runtime, array.getValueAtIndex(runtime, 2)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c2"));
    result[8] = processPoint(runtime, array.getValueAtIndex(runtime, 3)
                                          .asObject(runtime)
                                          .getProperty(runtime, "c1"));
    result[9] = processPoint(runtime, array.getValueAtIndex(runtime, 3)
                                          .asObject(runtime)
                                          .getProperty(runtime, "pos"));
    result[10] = processPoint(runtime, array.getValueAtIndex(runtime, 3)
                                           .asObject(runtime)
                                           .getProperty(runtime, "c2"));
    result[11] = processPoint(runtime, array.getValueAtIndex(runtime, 0)
                                           .asObject(runtime)
                                           .getProperty(runtime, "c1"));

    return result;
  }
  throw std::runtime_error("Invalid prop value for Patch received");
}

template <>
inline std::vector<SkRSXform> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  std::vector<SkRSXform> result;
  if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
    auto array = value.asObject(runtime).asArray(runtime);
    size_t size = array.size(runtime);
    result.reserve(size);

    for (size_t i = 0; i < size; i++) {
      result.push_back(getPropertyValue<SkRSXform>(
          runtime, array.getValueAtIndex(runtime, i)));
    }
  }
  return result;
}

template <>
inline std::vector<SkPoint> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  // Accepts an array of points or a Float32Array of interleaved x, y pairs.
  std::vector<SkPoint> result;
  JsiSkPoint::readPoints(runtime, value, result);
  return result;
}

template <>
inline std::vector<SkRect> getPropertyValue(jsi::Runtime &runtime,
                                            const jsi::Value &value) {
  std::vector<SkRect> result;
  if (value.isObject() && value.asObject(runtime).isArray(runtime)) {
    auto array = value.asObject(runtime).asArray(runtime);
    size_t size = array.size(runtime);
    result.reserve(size);

    for (size_t i = 0; i < size; i++) {
      auto rect = processRect(runtime, array.getValueAtIndex(runtime, i));
      if (rect) {
        result.push_back(*rect);
      } else {
        throw std::runtime_error("Invalid rect in array at index " +
                                 std::to_string(i));
      }
    }
  }
  return result;
}

template <>
inline std::vector<float> getPropertyValue(jsi::Runtime &runtime,
                                           const jsi::Value &value) {
  std::vector<float> result;

  if (value.isNumber()) {
    // If single number, create a vector with one element
    result.push_back(static_cast<float>(value.asNumber()));
  } else if (value.isObject()) {
    auto obj = value.asObject(runtime);
    if (obj.isArray(runtime)) {
      auto array = obj.asArray(runtime);
      size_t size = array.size(runtime);
      result.reserve(size);

      for (size_t i = 0; i < size; i++) {
        jsi::Value element = array.getValueAtIndex(runtime, i);
        if (element.isNumber()) {
          result.push_back(static_cast<float>(element.asNumber()));
        } else {
          throw std::runtime_error("Array elements must be numbers");
        }
      }
    } else {
      throw std::runtime_error("Expected array or number for vector<float>");
    }
  } else {
    throw std::runtime_error("Invalid value type for vector<float>");
  }

  return result;
}

template <>
inline std::vector<uint16_t> getPropertyValue(jsi::Runtime &runtime,
                                              const jsi::Value &value) {
  std::vector<uint16_t> result;

  if (value.isNumber()) {
    // If single number, create a vector with one element
    result.push_back(static_cast<float>(value.asNumber()));
  } else if (value.isObject()) {
    auto obj = value.asObject(runtime);
    if (obj.isArray(runtime)) {
      auto array = obj.asArray(runtime);
      size_t size = array.size(runtime);
      result.reserve(size);

      for (size_t i = 0; i < size; i++) {
        jsi::Value element = array.getValueAtIndex(runtime, i);
        if (element.isNumber()) {
          result.push_back(static_cast<uint16_t>(element.asNumber()));
        } else {
          throw std::runtime_error("Array elements must be numbers");
        }
      }
    } else {
      throw std::runtime_error("Expected array or number for vector<uint16_t>");
    }
  } else {
    throw std::runtime_error("Invalid value type for vector<uint16_t>");
  }

  return result;
}

template <>
inline bool getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  if (value.isBool()) {
    return value.asBool();
  }
  throw std::runtime_error("Invalid prop value for bool received");
}

//
template <typename T>
std::optional<T> makeOptionalPropertyValue(jsi::Runtime &runtime,
                                           const jsi::Value &value) {
  if (value.isNull() || value.isUndefined()) {
    return std::nullopt;
  }
  try {
    return getPropertyValue<T>(runtime, value);
  } catch (const std::runtime_error &) {
    return std::nullopt;
  }
}

template <>
inline std::optional<float> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  return makeOptionalPropertyValue<float>(runtime, value);
}

template <>
inline std::optional<SkPoint> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPoint>(runtime, value);
}

template <>
inline std::optional<SkColor> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  return makeOptionalPropertyValue<SkColor>(runtime, value);
}

template <>
inline std::optional<BlendModeValue> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  return makeOptionalPropertyValue<BlendModeValue>(runtime, value);
}

template <>
inline std::optional<SkBlendMode> getPropertyValue(jsi::Runtime &runtime,
                                                   const jsi::Value &value) {
  return makeOptionalPropertyValue<SkBlendMode>(runtime, value);
}

template <>
inline std::optional<SkMatrix> getPropertyValue(jsi::Runtime &runtime,
                                                const jsi::Value &value) {
  return makeOptionalPropertyValue<SkMatrix>(runtime, value);
}

template <>
inline std::optional<SkM44> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  return makeOptionalPropertyValue<SkM44>(runtime, value);
}

template <>
inline std::optional<bool> getPropertyValue(jsi::Runtime &runtime,
                                            const jsi::Value &value) {
  return makeOptionalPropertyValue<bool>(runtime, value);
}

template <>
inline std::optional<ClipDef> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  return makeOptionalPropertyValue<ClipDef>(runtime, value);
}

template <>
inline std::optional<Layer> getPropertyValue(jsi::Runtime &runtime,
                                             const jsi::Value &value) {
  return makeOptionalPropertyValue<Layer>(runtime, value);
}

template <>
inline std::optional<SkFont> getPropertyValue(jsi::Runtime &runtime,
                                              const jsi::Value &value) {
  return makeOptionalPropertyValue<SkFont>(runtime, value);
}

template <>
inline std::optional<SkPaint::Style> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPaint::Style>(runtime, value);
}

template <>
inline std::optional<SkPaint::Join> getPropertyValue(jsi::Runtime &runtime,
                                                     const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPaint::Join>(runtime, value);
}

template <>
inline std::optional<SkPaint::Cap> getPropertyValue(jsi::Runtime &runtime,
                                                    const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPaint::Cap>(runtime, value);
}

template <>
inline std::optional<SkRect> getPropertyValue(jsi::Runtime &runtime,
                                              const jsi::Value &value) {
  return makeOptionalPropertyValue<SkRect>(runtime, value);
}

template <>
inline std::optional<sk_sp<SkImage>> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  return makeOptionalPropertyValue<sk_sp<SkImage>>(runtime, value);
}

template <>
inline std::optional<SkSamplingOptions>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return makeOptionalPropertyValue<SkSamplingOptions>(runtime, value);
}

template <>
inline std::optional<StrokeOpts> getPropertyValue(jsi::Runtime &runtime,
                                                  const jsi::Value &value) {
  return makeOptionalPropertyValue<StrokeOpts>(runtime, value);
}

template <>
inline std::optional<std::vector<SkColor>>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return makeOptionalPropertyValue<std::vector<SkColor>>(runtime, value);
}

template <>
inline std::optional<std::vector<float>>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return makeOptionalPropertyValue<std::vector<float>>(runtime, value);
}

template <>
inline std::optional<SkTileMode> getPropertyValue(jsi::Runtime &runtime,
                                                  const jsi::Value &value) {
  return makeOptionalPropertyValue<SkTileMode>(runtime, value);
}

template <>
inline std::optional<SkPathFillType> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPathFillType>(runtime, value);
}

template <>
inline std::optional<SkColorChannel> getPropertyValue(jsi::Runtime &runtime,
                                                      const jsi::Value &value) {
  return makeOptionalPropertyValue<SkColorChannel>(runtime, value);
}

template <>
inline std::optional<Uniforms> getPropertyValue(jsi::Runtime &runtime,
                                                const jsi::Value &value) {
  return makeOptionalPropertyValue<Uniforms>(runtime, value);
}

template <>
inline std::optional<Radius> getPropertyValue(jsi::Runtime &runtime,
                                              const jsi::Value &value) {
  return makeOptionalPropertyValue<Radius>(runtime, value);
}

template <>
inline std::optional<SkRRect> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  return makeOptionalPropertyValue<SkRRect>(runtime, value);
}

template <>
inline std::optional<SkPaint> getPropertyValue(jsi::Runtime &runtime,
                                               const jsi::Value &value) {
  return makeOptionalPropertyValue<SkPaint>(runtime, value);
}

template <>
inline std::optional<std::vector<SkPoint>>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return makeOptionalPropertyValue<std::vector<SkPoint>>(runtime, value);
}

template <>
inline std::optional<std::vector<uint16_t>>
getPropertyValue(jsi::Runtime &runtime, const jsi::Value &value) {
  return makeOptionalPropertyValue<std::vector<uint16_t>>(runtime, value);
}

} // namespace RNSkia
