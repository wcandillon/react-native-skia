#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"

#include "Command.h"
#include "DrawingCtx.h"
#include "ReplayCache.h"
#include "ValueStore.h"
#include "Values.h"

namespace RNSkia {

/**
 * A recorded scene: the commands, immutable once recorded. The values of their
 * animated properties are not part of it: they are in the ValueStore of the
 * canvas, which the next recording of the canvas goes on with. Replaying is a
 * function of both; it needs no JS runtime.
 *
 * A replay takes the values published last and keeps them for its whole
 * duration, so a frame never sees half of a read, and no lock guards the
 * commands or the values: any number of threads can replay the recording at
 * once.
 *
 * Recorder (RNRecorder.h) records into it from the JS props of the scene
 * graph and reads the shared values.
 */
class Recording {
public:
  using CommandList = std::vector<std::unique_ptr<Command>>;

  /** `store` holds the values: a new one, or the one of the canvas. */
  explicit Recording(std::shared_ptr<ValueStore> store = nullptr)
      : _store(store != nullptr ? std::move(store)
                                : std::make_shared<ValueStore>()),
        _cells(_store), _readCount(_store->readCount()) {}
  Recording(const Recording &) = delete;
  Recording &operator=(const Recording &) = delete;

  /** Replays the commands with the values of the last read. */
  void play(DrawingCtx *ctx) const {
    // Kept until the replay is over: a read published meanwhile is for the
    // next one.
    const auto values = isAnimated() ? _store->values() : nullptr;
    CacheLease lease(*this);
    // Unset before `values` and `lease` go, even when a command throws: the
    // context must not point into them past the replay.
    struct Unset {
      DrawingCtx *ctx;
      ~Unset() {
        ctx->values = nullptr;
        ctx->cache = nullptr;
        ctx->statefulResources = nullptr;
      }
    } unset{ctx};
    ctx->values = values.get();
    ctx->cache = lease.cache();
    ctx->statefulResources = &_statefulResources;
    for (const auto &cmd : _commands) {
      playCommand(ctx, cmd.get());
    }
  }

  /**
   * Plays the recording into a picture. The cull rect is deliberately huge:
   * a recording is not tied to a view size.
   */
  sk_sp<SkPicture> makePicture() const {
    SkPictureRecorder pictureRecorder;
    SkISize size = SkISize::Make(2'000'000, 2'000'000);
    SkRect rect = SkRect::Make(size);
    auto canvas = pictureRecorder.beginRecording(rect, nullptr);
    DrawingCtx ctx(canvas);
    play(&ctx);
    return pictureRecorder.finishRecordingAsPicture();
  }

  /** Whether a shared value drives any property of the recording. */
  bool isAnimated() const { return !_cells.empty(); }

  /**
   * Whether there is a value for every shared value the recording reads.
   * Recording registers the reads without performing them: until each value
   * was read, or useCurrentValues() found them all in the store, a replay
   * would draw the animated properties unset.
   */
  bool isReady() const {
    if (_ready.load(std::memory_order_acquire)) {
      return true;
    }
    const bool ready = _cells.empty() || _store->readSince(_cells, _readCount);
    if (ready) {
      _ready.store(true, std::memory_order_release);
    }
    return ready;
  }

  /**
   * The cell to read an animated property from: the value with this ID, or
   * what it has under the key, as a T.
   */
  template <typename T>
  const ValueStore::Cell &animate(Prop<T> &prop, ValueStore::ValueID value,
                                  ValueStore::CellType type,
                                  const std::string *key = nullptr) {
    const auto &cell = _cells.add<T>(value, type, key);
    prop.animate(cell.cell, cell.version);
    _ready.store(false, std::memory_order_release);
    return cell;
  }

  /**
   * To call once everything is recorded. Whether the store holds a value for
   * every shared value the recording reads, as of its last read, that goes
   * with what is recorded (enough colors for the vertices, say). The
   * recording is then ready at once. Otherwise it is once every shared value
   * is read again.
   */
  bool useCurrentValues() {
    const auto values = _store->currentValues(_cells);
    if (values == nullptr) {
      return false;
    }
    if (std::any_of(
            _checks.begin(), _checks.end(),
            [&values](const auto &check) { return !check(values.get()); })) {
      // Not the reads so far: they are what does not go with it.
      _readCount = _store->readCount();
      return false;
    }
    _ready.store(true, std::memory_order_release);
    return true;
  }

  const std::shared_ptr<ValueStore> &store() const { return _store; }

  /** The error of the last read, while a shared value cannot be read. */
  std::optional<std::string> readError() const { return _store->readError(); }

protected:
  /**
   * Adds a check of the animated values against the rest of a command, for
   * useCurrentValues(): a command whose properties depend on each other.
   */
  void addCheck(std::function<bool(const ValueBlock *)> check) {
    _checks.push_back(std::move(check));
  }

  void pushCommand(std::unique_ptr<Command> command) {
    command->index = _commandCount++;
    auto &commands =
        _groupStack.empty() ? _commands : _groupStack.back()->children;
    commands.push_back(std::move(command));
  }

  /** Records a group; the commands recorded next are its children. */
  void pushGroup(std::unique_ptr<GroupCommand> group) {
    auto *opened = group.get();
    pushCommand(std::move(group));
    _groupStack.push_back(opened);
  }

  /**
   * Closes the group. Its child groups draw in the order of their z-index:
   * they are put in that order here, once, unless a shared value drives the
   * z-index of one of them, in which case each replay orders them.
   */
  void popGroup() {
    if (_groupStack.empty()) {
      return;
    }
    auto *group = _groupStack.back();
    _groupStack.pop_back();
    auto &children = group->children;
    // Only the groups that follow one another are ordered: a command between
    // two of them draws between them.
    for (size_t start = 0; start < children.size();) {
      if (children[start]->type != CommandType::Group) {
        start++;
        continue;
      }
      auto end = start;
      bool ordered = true;
      for (; end < children.size() && children[end]->type == CommandType::Group;
           end++) {
        const auto *child = static_cast<GroupCommand *>(children[end].get());
        if (child->zIndex.isAnimated()) {
          group->ordersAtReplay = true;
          return;
        }
        ordered = ordered && zIndexOf(child, nullptr) == 0.0f;
      }
      if (!ordered) {
        std::stable_sort(
            children.begin() + start, children.begin() + end,
            [](const std::unique_ptr<Command> &a,
               const std::unique_ptr<Command> &b) {
              return zIndexOf(static_cast<GroupCommand *>(a.get()), nullptr) <
                     zIndexOf(static_cast<GroupCommand *>(b.get()), nullptr);
            });
      }
      start = end;
    }
  }

  /**
   * Takes what the recording holds resources through (the commands, and the
   * values nothing else reads), for the caller to destroy where that is safe;
   * nullptr when it holds nothing.
   */
  std::shared_ptr<void> detachResources() {
    if (_commands.empty()) {
      return nullptr;
    }
    struct Resources {
      CommandList commands;
      ValueStore::CellRefs cells;
      ReplayCache cache;
    };
    _checks.clear();
    return std::make_shared<Resources>(
        Resources{std::move(_commands), std::move(_cells), std::move(_cache)});
  }

private:
  /**
   * The cache of the recording, for one replay at a time: a replay that
   * finds it taken (a snapshot drawn while the render thread replays) goes
   * without, and rebuilds what it needs. Never waits.
   */
  class CacheLease {
  public:
    explicit CacheLease(const Recording &recording) : _recording(recording) {
      _taken = !recording._cacheTaken.test_and_set(std::memory_order_acquire);
      if (_taken) {
        recording._cache.reserve(recording._commandCount);
      }
    }
    ~CacheLease() {
      if (_taken) {
        _recording._cacheTaken.clear(std::memory_order_release);
      }
    }
    CacheLease(const CacheLease &) = delete;
    CacheLease &operator=(const CacheLease &) = delete;

    ReplayCache *cache() const { return _taken ? &_recording._cache : nullptr; }

  private:
    const Recording &_recording;
    bool _taken;
  };

  struct PendingGroup {
    const GroupCommand *group;
    float zIndex;
    int order;
  };

  static float zIndexOf(const GroupCommand *group, const ValueBlock *values) {
    const auto zIndex = group->zIndex.get(values);
    if (!zIndex.has_value() || !std::isfinite(zIndex.value())) {
      return 0.0f;
    }
    return zIndex.value();
  }

  void flushPendingGroups(DrawingCtx *ctx,
                          std::vector<PendingGroup> &pendingGroups) const {
    if (pendingGroups.empty()) {
      return;
    }
    std::sort(pendingGroups.begin(), pendingGroups.end(),
              [](const PendingGroup &a, const PendingGroup &b) {
                if (a.zIndex == b.zIndex) {
                  return a.order < b.order;
                }
                return a.zIndex < b.zIndex;
              });
    for (const auto &pending : pendingGroups) {
      playGroup(ctx, pending.group);
    }
    pendingGroups.clear();
  }

  void playGroup(DrawingCtx *ctx, const GroupCommand *group) const {
    if (!group->ordersAtReplay) {
      for (const auto &child : group->children) {
        playCommand(ctx, child.get());
      }
      return;
    }
    std::vector<PendingGroup> pending;
    for (const auto &child : group->children) {
      if (child->type == CommandType::Group) {
        auto *childGroup = static_cast<const GroupCommand *>(child.get());
        pending.push_back({childGroup, zIndexOf(childGroup, ctx->values),
                           static_cast<int>(pending.size())});
      } else {
        flushPendingGroups(ctx, pending);
        playCommand(ctx, child.get());
      }
    }
    flushPendingGroups(ctx, pending);
  }

  void playCommand(DrawingCtx *ctx, const Command *cmd) const {
    if (cmd->type == CommandType::Group) {
      playGroup(ctx, static_cast<const GroupCommand *>(cmd));
      return;
    }
    if (!isDrawingCommand(cmd->type)) {
      cmd->play(ctx);
      return;
    }
    // A drawing is played with the node's own paint, then once per paint
    // declared on the node (its <Paint> children), as the JS player does.
    SkPaint paint(ctx->getPaint());
    paint.setAlphaf(paint.getAlphaf() * ctx->getOpacity());
    auto declarations = std::move(ctx->paintDeclarations);
    ctx->paintDeclarations.clear();
    ctx->pushPaint(paint);
    cmd->play(ctx);
    ctx->restorePaint();
    for (auto &layerPaint : declarations) {
      ctx->pushPaint(layerPaint);
      cmd->play(ctx);
      ctx->restorePaint();
    }
  }

  CommandList _commands;
  // The groups being recorded, innermost last.
  std::vector<GroupCommand *> _groupStack;
  uint32_t _commandCount = 0;

  // The values, and the cells of the store that the commands read.
  const std::shared_ptr<ValueStore> _store;
  ValueStore::CellRefs _cells;
  std::vector<std::function<bool(const ValueBlock *)>> _checks;
  // The reads of the store the recording cannot rely on: those before it.
  uint64_t _readCount;
  // Set once isReady(), on any thread; the recording then stays ready.
  mutable std::atomic<bool> _ready{false};

  // What the commands keep from one replay to the next (see ReplayCache),
  // for the replay that holds the lease.
  mutable ReplayCache _cache;
  mutable std::atomic_flag _cacheTaken;

  // For the commands that draw through an object that drawing changes (see
  // DrawingCtx::statefulResources): held for the time of that one draw.
  mutable std::mutex _statefulResources;
};

} // namespace RNSkia
