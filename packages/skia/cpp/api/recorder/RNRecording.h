#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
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
 * A recorded scene, what JS knows as a DisplayList: a tree of commands with a
 * group per node, immutable. RecordingBuilder makes it. The values of its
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
 */
class Recording {
public:
  /** Destroys what it is passed where that is safe. */
  using Release = std::function<void(std::shared_ptr<void>)>;

  /** Empty, for a RecordingBuilder to record into. */
  Recording(std::shared_ptr<ValueStore> store, uint64_t number, Release release)
      : _number(number), _store(std::move(store)),
        _readCount(_store->readCount()), _release(std::move(release)) {}
  Recording(const Recording &) = delete;
  Recording &operator=(const Recording &) = delete;

  /**
   * Runs on whichever thread drops the last reference: the UI thread when a
   * mapper is the last to let go of a replaced recording, a render thread when
   * a replay is. The commands and the values hold GPU backed resources
   * (images, pictures, paragraphs): `release` takes them.
   */
  ~Recording() {
    auto resources = detachResources();
    if (resources != nullptr && _release) {
      _release(std::move(resources));
    }
  }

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
   * To call before anything replays it. Whether the store holds a value for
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

  /** The shared values it reads, each one once. */
  const std::vector<ValueStore::ValueID> &valueIDs() const { return _valueIDs; }

  const std::shared_ptr<ValueStore> &store() const { return _store; }

  /** Its number in the NodeStore of the canvas. */
  uint64_t number() const { return _number; }

  /** The error of the last read, while a shared value cannot be read. */
  std::optional<std::string> readError() const { return _store->readError(); }

private:
  friend class RecordingBuilder;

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

  // Everything recorded is in this group, which draws its children in order.
  std::shared_ptr<GroupCommand> _root = std::make_shared<GroupCommand>();
  // Groups looked up and not drawn (see RecordingBuilder::insert).
  std::vector<std::shared_ptr<GroupCommand>> _unused;
  const uint64_t _number;

  // The values, the cells that the groups read (each group holds its own) and
  // the checks of the groups.
  const std::shared_ptr<ValueStore> _store;
  std::vector<const ValueStore::Cell *> _cells;
  std::vector<const GroupCommand::Check *> _checks;
  std::vector<ValueStore::ValueID> _valueIDs;
  // The reads of the store the recording cannot rely on: those before it.
  uint64_t _readCount;
  // Set once isReady(), on any thread; the recording then stays ready.
  mutable std::atomic<bool> _ready{false};
  const Release _release;
};

} // namespace RNSkia
