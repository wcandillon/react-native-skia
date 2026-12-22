#pragma once

#include <algorithm>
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
 * The animated values of a canvas, apart from the commands it draws: a command
 * holds the offset of each of its animated props (see Prop) and reads the
 * value from the block it is replayed with. The ValueStore lays the block
 * out.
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

  /** Binds to a slot the object another block binds to it: both share it. */
  void bind(int32_t slot, const ValueBlock &from) {
    _slots[slot] = from._slots[slot];
  }

  void unbind(int32_t slot) { _slots[slot] = nullptr; }

  /** Copies words from another block with the same layout. */
  void copy(int32_t offset, const ValueBlock &from, size_t count) {
    std::copy_n(from._words.begin() + offset, count, _words.begin() + offset);
  }

  void clear(int32_t offset, size_t count) {
    std::fill_n(_words.begin() + offset, count, 0);
  }

  bool covers(size_t words, size_t slots) const {
    return _words.size() >= words && _slots.size() >= slots;
  }

  /** Makes room for this many words and slots: zeros, and nothing bound. */
  void extend(size_t words, size_t slots) {
    _words.resize(std::max(words, _words.size()));
    _slots.resize(std::max(slots, _slots.size()));
  }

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

  /**
   * Reads the property from a cell of the block: the words of a numeric
   * value, the slot of an object, and the version of either.
   */
  void animate(int32_t cell, int32_t version) {
    _cell = cell;
    _version = version;
  }

  /**
   * The value to replay with: the recorded one, or the one of the block for
   * an animated property (the recorded one until a value was read for it:
   * the default of the property, which is not the same for every property
   * that reads the cell).
   */
  Value get(const ValueBlock *values) const {
    if (_cell < 0) {
      return _value;
    }
    if constexpr (kNumeric) {
      return values->template read<uint64_t>(_version) != 0
                 ? values->template read<T>(_cell)
                 : _value;
    } else {
      const T *object = values->template object<T>(_cell);
      return object != nullptr ? *object : _value;
    }
  }

private:
  T _value{};
  int32_t _cell = -1;
  int32_t _version = -1;
};

} // namespace RNSkia
