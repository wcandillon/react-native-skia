#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ReplayCache.h"
#include "Values.h"

namespace RNSkia {

/**
 * The current values of the shared values a canvas draws with. It outlives
 * the recordings of the canvas: a commit makes a new recording, which finds
 * the values the previous one was drawn with, and is drawn at once.
 *
 * A value has a cell per type it is read as, and per key when it is an object
 * read by key: every property that reads it the same way, in any recording
 * of the canvas, reads the same cell. A recording holds references to the
 * cells it reads, and a cell nothing refers to is freed (its object, an image
 * maybe, with it).
 *
 * The cells live in one ValueBlock, immutable once published. A read of the
 * shared values (see Read) fills a block of its own and publishes it in one
 * step; a replay keeps the block it started with. Nothing converts a value or
 * replays while holding the lock.
 *
 * It needs no JS runtime: a shared value is known by an ID (see
 * SharedValueIDs in Convertor.h). Any thread.
 */
class ValueStore {
public:
  using ValueID = uint64_t;
  /** Identifies how a value is converted: the address of the converter. */
  using CellType = void (*)();

  /** Where a value is, and how it is read. */
  struct Cell {
    ValueID value;
    CellType type;
    /** The key of the value that is read, for an object read by key. */
    std::optional<std::string> key;
    /** The words, or the slot of an object, in the block (see Prop). */
    int32_t cell;
    /** The words of its version: 0 until a value was written. */
    int32_t version;
    /** The number of words of the value, or 0 for an object. */
    size_t words;

  private:
    friend class ValueStore;
    enum class State { Unread, Read, Missing, Failed };

    // All under the lock of the store.
    State state = State::Unread;
    // The sequence number of the read the state comes from.
    uint64_t readAt = 0;
    bool written = false;
    size_t references = 0;
    // Whether it is in the list of the cells to free.
    bool isReleased = false;

    /**
     * Whether the cell stands for the value as of its last read. One that
     * could not be read, or whose key went missing, still holds the value it
     * had before: that is for the recordings that drew it already.
     */
    bool isCurrent() const {
      return state == State::Read || (state == State::Missing && !written);
    }
  };

private:
  struct Value {
    explicit Value(ValueID id) : id(id) {}
    const ValueID id;
    std::vector<Cell *> cells;
  };

public:
  /** References to cells, released together. */
  class CellRefs {
  public:
    explicit CellRefs(std::shared_ptr<ValueStore> store)
        : _store(std::move(store)) {}
    CellRefs(CellRefs &&other) noexcept
        : _store(other._store), _cells(std::move(other._cells)) {
      other._cells.clear();
    }
    CellRefs(const CellRefs &) = delete;
    CellRefs &operator=(const CellRefs &) = delete;
    CellRefs &operator=(CellRefs &&) = delete;
    ~CellRefs() { _store->release(_cells); }

    /** The cell for a value read as a T, or its key as a T. */
    template <typename T>
    const Cell &add(ValueID value, CellType type,
                    const std::string *key = nullptr) {
      _cells.push_back(
          _store->acquire(value, type, key,
                          Prop<T>::kNumeric ? ValueBlock::wordCount<T>() : 0));
      return *_cells.back();
    }

    bool empty() const { return _cells.empty(); }
    auto begin() const { return _cells.begin(); }
    auto end() const { return _cells.end(); }

  private:
    friend class ValueStore;
    std::shared_ptr<ValueStore> _store;
    std::vector<Cell *> _cells;
  };

  /**
   * Frees the cells released during its lifetime together, as it ends: many
   * references that go away one after the other (those of the nodes of a
   * scene) would each publish a block otherwise.
   */
  class ReleaseBatch {
  public:
    explicit ReleaseBatch(std::shared_ptr<ValueStore> store)
        : _store(std::move(store)) {
      std::lock_guard<std::mutex> lock(_store->_mutex);
      _store->_batches++;
    }
    ReleaseBatch(ReleaseBatch &&other) noexcept = default;
    ReleaseBatch(const ReleaseBatch &) = delete;
    ReleaseBatch &operator=(const ReleaseBatch &) = delete;
    ReleaseBatch &operator=(ReleaseBatch &&) = delete;
    ~ReleaseBatch() {
      if (_store != nullptr) {
        _store->endBatch();
      }
    }

  private:
    std::shared_ptr<ValueStore> _store;
  };

  ValueStore() = default;
  ValueStore(const ValueStore &) = delete;
  ValueStore &operator=(const ValueStore &) = delete;

  /** For the replays of the canvas. */
  ReplayCache replayCache;

  /** A new ID for a shared value, unique for the life of the process. */
  static ValueID nextValueID() {
    static std::atomic<ValueID> counter{0};
    return ++counter;
  }

  /** The values published last. They have every cell acquired so far. */
  std::shared_ptr<const ValueBlock> values() {
    // Released after the lock, like every block replaced below.
    std::shared_ptr<const ValueBlock> retired;
    std::lock_guard<std::mutex> lock(_mutex);
    return coverLocked(retired);
  }

  /**
   * The values published last if each of these cells is current in them,
   * nullptr otherwise.
   */
  std::shared_ptr<const ValueBlock>
  currentValues(const std::vector<const Cell *> &cells) {
    std::shared_ptr<const ValueBlock> retired;
    std::lock_guard<std::mutex> lock(_mutex);
    const bool current =
        std::all_of(cells.begin(), cells.end(),
                    [](const Cell *cell) { return cell->isCurrent(); });
    return current ? coverLocked(retired) : nullptr;
  }

  /** The number of reads started so far. */
  uint64_t readCount() const {
    std::lock_guard<std::mutex> lock(_mutex);
    return _reads;
  }

  /**
   * Whether each of these cells was read, without an error, by a read
   * started after the first `readCount` ones.
   */
  bool readSince(const std::vector<const Cell *> &cells,
                 uint64_t readCount) const {
    std::lock_guard<std::mutex> lock(_mutex);
    return std::all_of(
        cells.begin(), cells.end(), [readCount](const Cell *cell) {
          return cell->readAt > readCount && cell->state != Cell::State::Failed;
        });
  }

  /**
   * Registers a list of values that will be read together, in this order,
   * again and again (by a mapper); returns its ID. A reader is not tied to a
   * recording: it reads its values for every recording of the canvas. The
   * two opened last are kept, as the mapper of one runs until its stop
   * reaches the UI thread; a read by an older one is ignored.
   */
  double openReader(const std::vector<ValueID> &values) {
    std::lock_guard<std::mutex> lock(_mutex);
    Reader reader{static_cast<double>(nextReaderID()), {}};
    reader.values.reserve(values.size());
    for (const auto value : values) {
      reader.values.push_back(valueLocked(value));
    }
    std::swap(_readers[0], _readers[1]);
    std::swap(_readers[1], reader);
    // `reader` is the one that goes: so do the values only it still knew.
    std::vector<ValueID> dropped;
    dropped.reserve(reader.values.size());
    for (const auto &value : reader.values) {
      dropped.push_back(value->id);
    }
    reader.values.clear();
    for (const auto id : dropped) {
      forgetUnusedLocked(id);
    }
    return _readers[1].id;
  }

  /** Whether a reader reads these values, all different, and no other. */
  bool isReading(double readerId, const std::vector<ValueID> &values) const {
    std::lock_guard<std::mutex> lock(_mutex);
    const auto &reader = _readers[1];
    if (readerId == 0 || reader.id != readerId ||
        reader.values.size() != values.size()) {
      return false;
    }
    std::unordered_set<ValueID> read;
    read.reserve(values.size());
    for (const auto &value : reader.values) {
      read.insert(value->id);
    }
    return std::all_of(values.begin(), values.end(),
                       [&read](ValueID value) { return read.contains(value); });
  }

  /** The error of the last read, while a value cannot be read. */
  std::optional<std::string> readError() const {
    std::lock_guard<std::mutex> lock(_mutex);
    return _error;
  }

  /** The number of cells in use. */
  size_t cellCount() const {
    std::lock_guard<std::mutex> lock(_mutex);
    return _cells.size();
  }

  /**
   * One read of some of the shared values, by the caller, who converts each
   * of them and writes it to its cells in block(). Nothing sees the values
   * before publish(), and a Read that goes away without it changes nothing.
   *
   * Reads may overlap (a snapshot on the JS thread, the mapper on the UI
   * thread): each publishes the cells it read, on top of what the others
   * published meanwhile, and the read that started last wins a cell.
   */
  class Read {
  public:
    struct Entry {
      const Cell *cell;

    private:
      friend class ValueStore;
      Cell *target;
      std::optional<Cell::State> outcome;
      bool changed = false;
    };

    /** The values of a reader, or none if it is not known (anymore). */
    Read(std::shared_ptr<ValueStore> store, double readerId)
        : _store(std::move(store)) {
      std::shared_ptr<const ValueBlock> retired;
      {
        std::lock_guard<std::mutex> lock(_store->_mutex);
        for (const auto &reader : _store->_readers) {
          if (reader.id == readerId && readerId != 0) {
            _isKnown = true;
            beginLocked(reader.values, retired);
          }
        }
      }
      copyBase();
    }

    /** The values with these IDs, in this order. */
    Read(std::shared_ptr<ValueStore> store, const std::vector<ValueID> &values)
        : _store(std::move(store)), _isKnown(true) {
      std::shared_ptr<const ValueBlock> retired;
      {
        std::lock_guard<std::mutex> lock(_store->_mutex);
        std::vector<std::shared_ptr<Value>> list;
        list.reserve(values.size());
        for (const auto value : values) {
          const auto found = _store->_values.find(value);
          list.push_back(found != _store->_values.end()
                             ? found->second
                             : std::make_shared<Value>(value));
        }
        beginLocked(list, retired);
      }
      copyBase();
    }

    ~Read() {
      std::vector<Cell *> cells;
      cells.reserve(_entries.size());
      for (const auto &entry : _entries) {
        cells.push_back(entry.target);
      }
      _store->release(cells);
    }
    Read(const Read &) = delete;
    Read &operator=(const Read &) = delete;

    bool isKnown() const { return _isKnown; }

    /** The number of values to read. */
    size_t size() const { return _ends.size(); }

    /** The cells to write the value at `index` to. */
    std::span<Entry> entries(size_t index) {
      const auto start = index == 0 ? 0 : _ends[index - 1];
      return std::span<Entry>(_entries.data() + start, _ends[index] - start);
    }

    /** Where the values are written: holds those published before. */
    ValueBlock &block() { return *_next; }

    /** Whether the cell of an entry has held a value yet. */
    bool isWritten(const Entry &entry) const {
      return _next->read<uint64_t>(entry.cell->version) != 0;
    }

    /** The value was written; `changed` when it is another one. */
    void onRead(Entry &entry, bool changed) {
      entry.outcome = Cell::State::Read;
      entry.changed = changed;
    }

    /** The value has nothing under the key: the cell stays as it is. */
    void onMissing(Entry &entry) { entry.outcome = Cell::State::Missing; }

    /** The value is not valid for the cell, which stays as it is. */
    void onFailed(Entry &entry, const char *error) {
      entry.outcome = Cell::State::Failed;
      if (!_error) {
        _error = error;
      }
    }

    /**
     * Publishes the values, in one step, for the replays that start from
     * here on. Returns the first error if it is one to report: the same one,
     * read after read, is returned once until a read succeeds (the mapper
     * reads at every change).
     */
    std::optional<std::string> publish() { return _store->publish(*this); }

  private:
    friend class ValueStore;

    void beginLocked(const std::vector<std::shared_ptr<Value>> &values,
                     std::shared_ptr<const ValueBlock> &retired) {
      _sequence = ++_store->_reads;
      _base = _store->coverLocked(retired);
      _ends.reserve(values.size());
      _entries.reserve(values.size());
      for (const auto &value : values) {
        for (auto *cell : value->cells) {
          cell->references++;
          Entry entry;
          entry.cell = cell;
          entry.target = cell;
          _entries.push_back(entry);
        }
        _ends.push_back(_entries.size());
      }
    }

    // Outside the lock: no replay or commit waits for it.
    void copyBase() {
      _next = _base != nullptr ? std::make_shared<ValueBlock>(*_base)
                               : std::make_shared<ValueBlock>();
    }

    std::shared_ptr<ValueStore> _store;
    bool _isKnown = false;
    uint64_t _sequence = 0;
    std::shared_ptr<const ValueBlock> _base;
    std::shared_ptr<ValueBlock> _next;
    // The cells of the values one after the other, and where each one ends.
    std::vector<Entry> _entries;
    std::vector<size_t> _ends;
    std::optional<std::string> _error;
  };

private:
  struct Reader {
    double id = 0;
    std::vector<std::shared_ptr<Value>> values;
  };

  /** What a cell is looked up by; the key is the one of the cell. */
  struct CellKey {
    ValueID value;
    CellType type;
    std::optional<std::string_view> key;

    bool operator==(const CellKey &) const = default;
    struct Hash {
      size_t operator()(const CellKey &k) const {
        auto hash = std::hash<ValueID>{}(k.value);
        const auto combine = [&hash](size_t other) {
          hash ^= other + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        };
        combine(std::hash<CellType>{}(k.type));
        combine(std::hash<std::optional<std::string_view>>{}(k.key));
        return hash;
      }
    };
  };

  static constexpr size_t kVersionWords = ValueBlock::wordCount<uint64_t>();

  static uint64_t nextReaderID() {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
  }

  static CellKey keyOf(const Cell &cell) {
    return {cell.value, cell.type,
            cell.key ? std::optional<std::string_view>(*cell.key)
                     : std::nullopt};
  }

  /**
   * The cell a value is read through, with a reference to it. One that is
   * not current is left to the recordings that draw it: a new recording
   * starts with a cell of its own, unread.
   */
  Cell *acquire(ValueID value, CellType type, const std::string *key,
                size_t words) {
    std::lock_guard<std::mutex> lock(_mutex);
    const auto found =
        _index.find({value, type,
                     key != nullptr ? std::optional<std::string_view>(*key)
                                    : std::nullopt});
    if (found != _index.end()) {
      auto *cell = found->second;
      if (cell->isCurrent() || cell->state == Cell::State::Unread) {
        cell->references++;
        return cell;
      }
      _index.erase(found);
    }
    auto owned = std::make_unique<Cell>();
    auto *cell = owned.get();
    cell->value = value;
    cell->type = type;
    if (key != nullptr) {
      cell->key = *key;
    }
    cell->words = words;
    // The version is followed by the value.
    cell->version = allocateLocked(_freeWords[kVersionWords + words],
                                   _wordCount, kVersionWords + words);
    cell->cell = words > 0 ? cell->version + static_cast<int32_t>(kVersionWords)
                           : allocateLocked(_freeSlots, _slotCount, 1);
    cell->references = 1;
    valueLocked(value)->cells.push_back(cell);
    _index.emplace(keyOf(*cell), cell);
    _cells.emplace(cell, std::move(owned));
    return cell;
  }

  static int32_t allocateLocked(std::vector<int32_t> &free, size_t &count,
                                size_t size) {
    if (!free.empty()) {
      const auto offset = free.back();
      free.pop_back();
      return offset;
    }
    const auto offset = static_cast<int32_t>(count);
    count += size;
    return offset;
  }

  /** Drops a reference to each cell, and frees those that had no other. */
  void release(const std::vector<Cell *> &cells) {
    if (cells.empty()) {
      return;
    }
    // Both hold objects of the values, which may be the last to do so.
    std::shared_ptr<const ValueBlock> retired;
    std::shared_ptr<const ValueBlock> replaced;
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto *cell : cells) {
      if (--cell->references == 0 && !cell->isReleased) {
        cell->isReleased = true;
        _released.push_back(cell);
      }
    }
    if (_batches == 0) {
      freeReleasedLocked(retired, replaced);
    }
  }

  void endBatch() {
    std::shared_ptr<const ValueBlock> retired;
    std::shared_ptr<const ValueBlock> replaced;
    std::lock_guard<std::mutex> lock(_mutex);
    if (--_batches == 0) {
      freeReleasedLocked(retired, replaced);
    }
  }

  void freeReleasedLocked(std::shared_ptr<const ValueBlock> &retired,
                          std::shared_ptr<const ValueBlock> &replaced) {
    std::vector<Cell *> unused;
    for (auto *cell : std::exchange(_released, {})) {
      cell->isReleased = false;
      // Unless a recording took it since.
      if (cell->references == 0) {
        unused.push_back(cell);
      }
    }
    if (unused.empty()) {
      return;
    }
    // The next cell to use the same words must find no value there.
    auto next = std::make_shared<ValueBlock>(*coverLocked(retired));
    std::unordered_map<ValueID, bool> values;
    for (auto *cell : unused) {
      next->clear(cell->version, kVersionWords + cell->words);
      _freeWords[kVersionWords + cell->words].push_back(cell->version);
      if (cell->words == 0) {
        next->unbind(cell->cell);
        _freeSlots.push_back(cell->cell);
      }
      const auto found = _index.find(keyOf(*cell));
      if (found != _index.end() && found->second == cell) {
        _index.erase(found);
      }
      values.try_emplace(cell->value, true);
    }
    for (const auto &[id, _] : values) {
      std::erase_if(_values.at(id)->cells,
                    [](const Cell *cell) { return cell->references == 0; });
      forgetUnusedLocked(id);
    }
    for (auto *cell : unused) {
      _cells.erase(cell);
    }
    replaced = std::exchange(_published, std::move(next));
  }

  std::shared_ptr<Value> valueLocked(ValueID id) {
    auto &value = _values[id];
    if (value == nullptr) {
      value = std::make_shared<Value>(id);
    }
    return value;
  }

  /** Forgets a value without a cell that no reader reads. */
  void forgetUnusedLocked(ValueID id) {
    const auto found = _values.find(id);
    // The readers hold the other references, under the lock too.
    if (found != _values.end() && found->second->cells.empty() &&
        found->second.use_count() == 1) {
      _values.erase(found);
    }
  }

  /** The published block, with the cells acquired since, unwritten. */
  const std::shared_ptr<const ValueBlock> &
  coverLocked(std::shared_ptr<const ValueBlock> &retired) {
    if (_published == nullptr || !_published->covers(_wordCount, _slotCount)) {
      auto next = _published != nullptr
                      ? std::make_shared<ValueBlock>(*_published)
                      : std::make_shared<ValueBlock>();
      next->extend(_wordCount, _slotCount);
      retired = std::exchange(_published, std::move(next));
    }
    return _published;
  }

  static void copyCell(const Cell &cell, const ValueBlock &from,
                       ValueBlock &to) {
    if (cell.words > 0) {
      to.copy(cell.cell, from, cell.words);
    } else {
      to.bind(cell.cell, from);
    }
  }

  std::optional<std::string> publish(Read &read) {
    std::shared_ptr<const ValueBlock> retired;
    std::shared_ptr<const ValueBlock> replaced;
    std::lock_guard<std::mutex> lock(_mutex);
    // Usually nothing was published since the read started, and its block
    // is the next one. Otherwise its cells go on top of the latest block.
    const bool overtaken = _published != read._base;
    auto next = overtaken ? std::make_shared<ValueBlock>(*coverLocked(retired))
                          : read._next;
    const auto version = _version + 1;
    bool changed = false;
    for (auto &entry : read._entries) {
      auto &cell = *entry.target;
      if (!entry.outcome) {
        continue;
      }
      if (cell.readAt > read._sequence) {
        // A read that started after this one has published: its value is the
        // more recent one. Without another block since, that is the one of
        // the base.
        if (!overtaken && entry.changed) {
          copyCell(cell, *read._base, *next);
        }
        continue;
      }
      cell.readAt = read._sequence;
      cell.state = *entry.outcome;
      if (*entry.outcome != Cell::State::Read) {
        continue;
      }
      cell.written = true;
      if (overtaken) {
        if (!entry.changed && next->read<uint64_t>(cell.version) ==
                                  read._base->read<uint64_t>(cell.version)) {
          continue;
        }
        copyCell(cell, *read._next, *next);
      } else if (!entry.changed) {
        continue;
      }
      next->write(cell.version, version);
      changed = true;
    }
    if (changed) {
      _version = version;
      replaced = std::exchange(_published, std::move(next));
    }
    _error = read._error;
    if (_error == _reportedError) {
      return std::nullopt;
    }
    _reportedError = _error;
    return _error;
  }

  // Held to look cells up and to swap blocks, never across a conversion or
  // a replay.
  mutable std::mutex _mutex;
  std::shared_ptr<const ValueBlock> _published;
  // The version given to what a read changed: a greater one each time, so
  // that the greatest version of some cells tells whether any changed.
  uint64_t _version = 0;
  uint64_t _reads = 0;

  std::unordered_map<const Cell *, std::unique_ptr<Cell>> _cells;
  // The cell a new recording gets for a value.
  std::unordered_map<CellKey, Cell *, CellKey::Hash> _index;
  std::unordered_map<ValueID, std::shared_ptr<Value>> _values;
  Reader _readers[2];

  // The cells to free once no batch is left.
  std::vector<Cell *> _released;
  size_t _batches = 0;

  // The size of the block, and the freed parts of it, by number of words.
  size_t _wordCount = 0;
  size_t _slotCount = 0;
  std::unordered_map<size_t, std::vector<int32_t>> _freeWords;
  std::vector<int32_t> _freeSlots;

  std::optional<std::string> _error;
  std::optional<std::string> _reportedError;
};

} // namespace RNSkia
