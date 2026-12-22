#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"

#include "Command.h"
#include "DrawingCtx.h"
#include "NodeStore.h"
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
 * It may share groups of commands with the recording before it (see
 * NodeStore).
 *
 * Recorder (RNRecorder.h) records into it from the JS props of the scene
 * graph and reads the shared values.
 */
class Recording {
public:
  /** `store` holds the values: a new one, or the one of the canvas. */
  explicit Recording(std::shared_ptr<ValueStore> store = nullptr)
      : _store(store != nullptr ? std::move(store)
                                : std::make_shared<ValueStore>()),
        _readCount(_store->readCount()) {}
  Recording(const Recording &) = delete;
  Recording &operator=(const Recording &) = delete;

  /** Replays the commands with the values of the last read. */
  void play(DrawingCtx *ctx) const {
    // Kept until the replay is over: a read published meanwhile is for the
    // next one.
    const auto values = isAnimated() ? _store->values() : nullptr;
    ReplayCache::Lease lease(_store->replayCache);
    // Unset before `values` and `lease` go, even when a command throws: the
    // context must not point into them past the replay.
    struct Unset {
      DrawingCtx *ctx;
      ~Unset() {
        ctx->values = nullptr;
        ctx->hasCache = false;
        ctx->statefulResources = nullptr;
      }
    } unset{ctx};
    ctx->values = values.get();
    ctx->hasCache = static_cast<bool>(lease);
    ctx->statefulResources = &_store->replayCache.statefulResources;
    for (const auto &cmd : _root->children) {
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
    auto &group = *_groupStack.back();
    const auto &cell =
        resourcesOf(group).cells.template add<T>(value, type, key);
    prop.animate(cell.cell, cell.version);
    group.isAnimated = true;
    _cells.push_back(&cell);
    addValue(value);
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
            [&values](const auto *check) { return !(*check)(values.get()); })) {
      // Not the reads so far: they are what does not go with it.
      _readCount = _store->readCount();
      return false;
    }
    _ready.store(true, std::memory_order_release);
    return true;
  }

  /**
   * Adds the groups of these nodes, all of them, and returns true. When some
   * have to be recorded, it adds none, sets their handles to 0 and returns
   * false.
   */
  bool retain(const NodeStore &nodes, double *handles, size_t count) {
    std::vector<std::shared_ptr<GroupCommand>> groups;
    groups.reserve(count);
    for (size_t i = 0; i < count; i++) {
      auto group = nodes.find(handles[i]);
      if (group == nullptr) {
        handles[i] = 0;
      } else {
        groups.push_back(std::move(group));
      }
    }
    if (groups.size() < count) {
      // Released with the recording: this could be the last reference to a
      // group (see detachResources).
      _unused.insert(_unused.end(), groups.begin(), groups.end());
      return false;
    }
    auto &parent = *_groupStack.back();
    parent.children.reserve(parent.children.size() + count);
    for (auto &group : groups) {
      group->walk([](const GroupCommand &in) { return in.isAnimated; },
                  [this](GroupCommand &in) { addAnimated(in); });
      parent.isAnimated |= group->isAnimated;
      parent.hasSources |= group->hasSources;
      parent.children.push_back(std::move(group));
    }
    return true;
  }

  /** The number of the recording in the NodeStore it takes groups from. */
  void setNumber(uint64_t number) { _number = number; }

  /** The shared values it reads, each one once. */
  const std::vector<ValueStore::ValueID> &valueIDs() const { return _valueIDs; }

  /**
   * An object of the group being recorded that JS can change: whether it is
   * still as it was.
   */
  void addSource(GroupCommand::Source source) {
    auto &group = *_groupStack.back();
    resourcesOf(group).sources.push_back(std::move(source));
    group.hasSources = true;
  }

  const std::shared_ptr<ValueStore> &store() const { return _store; }

  /** The error of the last read, while a shared value cannot be read. */
  std::optional<std::string> readError() const { return _store->readError(); }

protected:
  /**
   * Adds a check of the animated values against the rest of a command, for
   * useCurrentValues(): a command whose properties depend on each other.
   */
  void addCheck(GroupCommand::Check check) {
    auto &checks = resourcesOf(*_groupStack.back()).checks;
    checks.push_back(std::move(check));
    _checks.push_back(&checks.back());
  }

  void pushCommand(std::shared_ptr<Command> command) {
    _groupStack.back()->children.push_back(std::move(command));
  }

  /**
   * Records a group; what is recorded next, its own properties first, is in
   * it.
   */
  GroupCommand &pushGroup() {
    auto group = std::make_shared<GroupCommand>();
    auto &opened = *group;
    pushCommand(std::move(group));
    _groupStack.push_back(&opened);
    return opened;
  }

  /**
   * Closes the group. Its child groups draw in the order of their z-index:
   * they are put in that order here, once, unless a shared value drives the
   * z-index of one of them, in which case each replay orders them. Returns
   * the group.
   */
  std::shared_ptr<GroupCommand> popGroup() {
    if (_groupStack.size() < 2) {
      return nullptr;
    }
    auto *group = _groupStack.back();
    _groupStack.pop_back();
    group->recordedIn = _number;
    auto &parent = *_groupStack.back();
    parent.isAnimated |= group->isAnimated;
    parent.hasSources |= group->hasSources;
    orderChildren(group);
    return std::static_pointer_cast<GroupCommand>(parent.children.back());
  }

  static void orderChildren(GroupCommand *group) {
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
            [](const std::shared_ptr<Command> &a,
               const std::shared_ptr<Command> &b) {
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
    if (_root->children.empty() && _unused.empty()) {
      return nullptr;
    }
    struct Resources {
      // The first member goes last.
      ValueStore::ReleaseBatch batch;
      std::shared_ptr<GroupCommand> root;
      std::vector<std::shared_ptr<GroupCommand>> unused;
    };
    return std::make_shared<Resources>(
        Resources{ValueStore::ReleaseBatch(_store), std::move(_root),
                  std::move(_unused)});
  }

private:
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

  GroupCommand::Resources &resourcesOf(GroupCommand &group) {
    if (group.resources == nullptr) {
      group.resources = std::make_unique<GroupCommand::Resources>(_store);
    }
    return *group.resources;
  }

  /** A group of another recording reads its values in this one too. */
  void addAnimated(GroupCommand &group) {
    group.recordedIn = _number;
    if (group.resources == nullptr) {
      return;
    }
    for (const auto *cell : group.resources->cells) {
      _cells.push_back(cell);
      addValue(cell->value);
    }
    for (const auto &check : group.resources->checks) {
      _checks.push_back(&check);
    }
    _ready.store(false, std::memory_order_release);
  }

  void addValue(ValueStore::ValueID value) {
    if (_knownValues.insert(value).second) {
      _valueIDs.push_back(value);
    }
    _ready.store(false, std::memory_order_release);
  }

  // Everything recorded is in this group, which draws its children in order.
  std::shared_ptr<GroupCommand> _root = std::make_shared<GroupCommand>();
  // The groups being recorded, innermost last.
  std::vector<GroupCommand *> _groupStack{_root.get()};
  std::vector<std::shared_ptr<GroupCommand>> _unused;
  uint64_t _number = 0;

  // The values, the cells that the groups read (each group holds its own) and
  // the checks of the groups.
  const std::shared_ptr<ValueStore> _store;
  std::vector<const ValueStore::Cell *> _cells;
  std::vector<const GroupCommand::Check *> _checks;
  std::vector<ValueStore::ValueID> _valueIDs;
  std::unordered_set<ValueStore::ValueID> _knownValues;
  // The reads of the store the recording cannot rely on: those before it.
  uint64_t _readCount;
  // Set once isReady(), on any thread; the recording then stays ready.
  mutable std::atomic<bool> _ready{false};
};

} // namespace RNSkia
