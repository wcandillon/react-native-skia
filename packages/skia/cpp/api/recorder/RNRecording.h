#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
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
#include "Values.h"

namespace RNSkia {

/**
 * A recorded scene, as two separate things: the commands, immutable once
 * recorded, and the values of their animated properties (a ValueBlock, see
 * Values.h). Replaying is a function of both; it needs no JS runtime.
 *
 * A read of the shared values never touches the block a replay draws with:
 * it fills a block of its own and publishes it in one step. A replay takes
 * the block published last and keeps it for its whole duration, so a frame
 * never sees half of a read, and no lock guards the commands or the values:
 * any number of threads can replay the recording at once.
 *
 * Recorder (RNRecorder.h) records into it from the JS props of the scene
 * graph and reads the shared values.
 */
class Recording {
public:
  using CommandList = std::vector<std::unique_ptr<Command>>;

  Recording() = default;
  Recording(const Recording &) = delete;
  Recording &operator=(const Recording &) = delete;

  /** Replays the commands with the values of the last read. */
  void play(DrawingCtx *ctx) const {
    // Kept until the replay is over: a read published meanwhile is for the
    // next one.
    const auto values = publishedValues();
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
  bool isAnimated() const { return layout.size() > 0; }

  /**
   * Whether the recording holds a value for every shared value it reads.
   * Recording registers the reads without performing them: until the first
   * read of every value, the animated properties are unset and a replay would
   * draw them wrong. A recording without shared values is complete as
   * recorded.
   */
  bool isReady() const {
    return _readSize.load(std::memory_order_acquire) == layout.size();
  }

  /** The error of the last read, while a shared value cannot be read. */
  std::optional<std::string> readError() const {
    std::lock_guard<std::mutex> lock(_publishMutex);
    return _readError;
  }

protected:
  /**
   * The cells of the animated properties, each holding its initial value.
   * Recording adds to it; nothing writes to it afterwards.
   */
  ValueBlock layout;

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

  /** A new value for the version of a command (see Command::versionCell). */
  uint64_t nextVersion() {
    return _versions.fetch_add(1, std::memory_order_relaxed) + 1;
  }

  /**
   * Starts a read of the shared values: a block of its own to write the
   * values read into, holding the values published last. Nothing else sees
   * it until endRead(), so the caller converts without any lock (a
   * conversion calls into the JS runtime, which nothing may wait for).
   */
  std::shared_ptr<ValueBlock> beginRead() const {
    const auto published = publishedBlock();
    auto next = published != nullptr ? std::make_shared<ValueBlock>(*published)
                                     : std::make_shared<ValueBlock>();
    next->extend(layout);
    return next;
  }

  /**
   * Publishes the values of a read, in one step, for the replays that start
   * from here on. `error` is the first value that could not be read (invalid
   * for its prop): it leaves that property as it was, and the recording is
   * not ready before a read of every value (`everyValue`) succeeds. Returns
   * the error to report: the same failure, read after read, is returned
   * again only once a read has succeeded in between (the mapper reads at
   * every change).
   */
  std::optional<std::string> endRead(std::shared_ptr<ValueBlock> next,
                                     std::optional<std::string> error,
                                     bool everyValue,
                                     bool everySelector = true) {
    const auto size = next->size();
    // Released after the lock: it may be the last reference to the objects
    // the previous values held.
    std::shared_ptr<const ValueBlock> retired = std::move(next);
    std::lock_guard<std::mutex> lock(_publishMutex);
    _published.swap(retired);
    _canInherit = everyValue && everySelector && !error;
    if (error) {
      _readError = std::move(error);
      if (_readErrorReported) {
        return std::nullopt;
      }
      _readErrorReported = true;
      return _readError;
    }
    _readError.reset();
    _readErrorReported = false;
    if (everyValue) {
      _readSize.store(size, std::memory_order_release);
    }
    return std::nullopt;
  }

  /**
   * Takes what the recording holds resources through (the commands and the
   * values), for the caller to destroy where that is safe; nullptr when it
   * holds nothing.
   */
  std::shared_ptr<void> detachResources() {
    if (_commands.empty()) {
      return nullptr;
    }
    struct Resources {
      CommandList commands;
      ValueBlock layout;
      std::shared_ptr<const ValueBlock> published;
      ReplayCache cache;
    };
    std::lock_guard<std::mutex> lock(_publishMutex);
    return std::make_shared<Resources>(
        Resources{std::move(_commands), std::move(layout),
                  std::move(_published), std::move(_cache)});
  }

  /**
   * Take the block and check its read under the same lock. An update that
   * failed or skipped a selector can leave old values in a ready recording.
   * They belong to that recording's properties only.
   */
  std::shared_ptr<const ValueBlock> inheritableBlock() const {
    std::lock_guard<std::mutex> lock(_publishMutex);
    return _canInherit && _published->covers(layout) ? _published : nullptr;
  }

private:
  /** The block published last, or nullptr before the first read. */
  std::shared_ptr<const ValueBlock> publishedBlock() const {
    std::lock_guard<std::mutex> lock(_publishMutex);
    return _published;
  }

  /** The values to replay with, or nullptr when nothing is animated. */
  std::shared_ptr<const ValueBlock> publishedValues() const {
    if (!isAnimated()) {
      return nullptr;
    }
    auto published = publishedBlock();
    if (published != nullptr && published->covers(layout)) {
      return published;
    }
    // Nothing was read yet, or the recording went on after the last read
    // (makePicture() reads, and a recording can resume after it): the cells
    // that were not read replay with their initial value.
    auto values = published != nullptr
                      ? std::make_shared<ValueBlock>(*published)
                      : std::make_shared<ValueBlock>();
    values->extend(layout);
    return values;
  }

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
  // Unique across the reads of the recording, whichever thread they run on:
  // two reads that write different values never give a command the same
  // version.
  std::atomic<uint64_t> _versions{0};

  // What the commands keep from one replay to the next (see ReplayCache),
  // for the replay that holds the lease.
  mutable ReplayCache _cache;
  mutable std::atomic_flag _cacheTaken;

  // For the commands that draw through an object that drawing changes (see
  // DrawingCtx::statefulResources): held for the time of that one draw.
  mutable std::mutex _statefulResources;

  // Held for the time it takes to copy or swap a pointer, never across a
  // conversion or a replay.
  mutable std::mutex _publishMutex;
  // The values of the last read. Immutable once published.
  std::shared_ptr<const ValueBlock> _published;
  // Whether every binding was supplied by the read that published this block.
  bool _canInherit = false;
  // The error of the last read, when a shared value could not be read (a
  // value invalid for its prop), until a read succeeds, and whether that
  // read returned it to its caller. Under _publishMutex.
  std::optional<std::string> _readError;
  bool _readErrorReported = false;

  // The size of the layout as of the last read of every shared value: set on
  // whichever runtime performs it, and checked by the producer before it
  // replays (another thread), hence atomic.
  std::atomic<size_t> _readSize{0};
};

} // namespace RNSkia
