#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace RNSkia {

/**
 * The animated values of a recording, apart from its commands: a command
 * holds the offset of each of its animated props (see Prop) and reads the
 * value from the block it is replayed with.
 *
 * Numeric values (anything trivially copyable: numbers, points, colors,
 * matrices, enums) are words of one flat buffer. The others (paths, images,
 * text, uniforms) are immutable objects bound to a slot: an update binds a new
 * object and never changes one in place, so a copy of the block shares them
 * and keeps them alive for as long as a replay reads them.
 */
class ValueBlock {
public:
  template <typename T> static constexpr size_t wordCount() {
    return (sizeof(T) + sizeof(uint32_t) - 1) / sizeof(uint32_t);
  }

  /** Reserves the words of a T holding `initial`; returns their offset. */
  template <typename T> int32_t allocate(const T &initial) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto offset = static_cast<int32_t>(_words.size());
    _words.resize(_words.size() + wordCount<T>());
    write(offset, initial);
    return offset;
  }

  /** Reserves an object slot, unbound; returns its index. */
  int32_t allocateSlot() {
    _slots.emplace_back();
    return static_cast<int32_t>(_slots.size() - 1);
  }

  template <typename T> T read(int32_t offset) const {
    static_assert(std::is_trivially_copyable_v<T>);
    // Copied out rather than aliased: the words are not aligned for T, and a
    // value the caller owns can cache what it computes lazily (the type mask
    // of an SkMatrix) without writing into the shared block.
    alignas(T) std::byte storage[sizeof(T)];
    std::memcpy(storage, _words.data() + offset, sizeof(T));
    return *std::launder(reinterpret_cast<const T *>(storage));
  }

  template <typename T> void write(int32_t offset, const T &value) {
    static_assert(std::is_trivially_copyable_v<T>);
    std::memcpy(_words.data() + offset, &value, sizeof(T));
  }

  /** The object bound to a slot, or nullptr while nothing was bound. */
  template <typename T> const T *object(int32_t slot) const {
    return static_cast<const T *>(_slots[slot].get());
  }

  template <typename T>
  void bind(int32_t slot, std::shared_ptr<const T> object) {
    _slots[slot] = std::move(object);
  }

  /**
   * Binds to a slot the object another block binds to one of its own: both
   * share it, as two copies of a block do.
   */
  void bind(int32_t slot, const ValueBlock &from, int32_t fromSlot) {
    _slots[slot] = from._slots[fromSlot];
  }

  /** Whether the block has the cells of `layout`, all of them. */
  bool covers(const ValueBlock &layout) const {
    return _words.size() == layout._words.size() &&
           _slots.size() == layout._slots.size();
  }

  /**
   * Appends the cells `layout` has beyond this block, with their initial
   * values: cells are only ever added, at the end.
   */
  void extend(const ValueBlock &layout) {
    if (_words.size() < layout._words.size()) {
      _words.insert(_words.end(), layout._words.begin() + _words.size(),
                    layout._words.end());
    }
    if (_slots.size() < layout._slots.size()) {
      _slots.insert(_slots.end(), layout._slots.begin() + _slots.size(),
                    layout._slots.end());
    }
  }

  /** The number of words and slots: zero without an animated property. */
  size_t size() const { return _words.size() + _slots.size(); }

private:
  std::vector<uint32_t> _words;
  std::vector<std::shared_ptr<const void>> _slots;
};

/**
 * A property of a command. It holds the value recorded for it, and, when a
 * shared value drives it, the cell of the value block its current value is
 * read from at replay: the command itself never changes once recorded.
 */
template <typename T> class Prop {
public:
  /** Whether an animated value of this type lives in the words of a block. */
  static constexpr bool kNumeric = std::is_trivially_copyable_v<T>;
  using Value = std::conditional_t<kNumeric, T, const T &>;

  Prop() = default;
  Prop(T value) : _value(std::move(value)) {} // NOLINT: implicit on purpose

  Prop &operator=(T value) {
    _value = std::move(value);
    return *this;
  }

  bool isAnimated() const { return _cell >= 0; }

  /** Reserves the cell the animated value is read from; returns it. */
  int32_t animate(ValueBlock &layout) {
    if constexpr (kNumeric) {
      _cell = layout.allocate(_value);
    } else {
      _cell = layout.allocateSlot();
    }
    return _cell;
  }

  /**
   * The value to replay with: the recorded one, or the one of the block for
   * an animated property (the recorded one until a value was read for it).
   */
  Value get(const ValueBlock *values) const {
    if (_cell < 0) {
      return _value;
    }
    if constexpr (kNumeric) {
      return values->template read<T>(_cell);
    } else {
      const T *object = values->template object<T>(_cell);
      return object != nullptr ? *object : _value;
    }
  }

private:
  T _value{};
  int32_t _cell = -1;
};

} // namespace RNSkia
