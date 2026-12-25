#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "Command.h"
#include "NodeStore.h"
#include "RNRecording.h"
#include "ValueStore.h"

namespace RNSkia {

/**
 * Builds a recording, on the JS thread, then hands it out (finish), whole and
 * immutable: only the builder can add to it. It needs no JS runtime: Recorder
 * (RNRecorder.h) is what records the JS props of the scene graph.
 */
class RecordingBuilder {
public:
  /**
   * `store` holds the values: the one of the canvas, or a new one. `number` is
   * the number of the recording in the NodeStore it takes groups from.
   */
  explicit RecordingBuilder(std::shared_ptr<ValueStore> store = nullptr,
                            uint64_t number = 0,
                            Recording::Release release = nullptr)
      : _recording(std::make_shared<Recording>(
            store != nullptr ? std::move(store)
                             : std::make_shared<ValueStore>(),
            number, std::move(release))),
        _groupStack{_recording->_root.get()} {}
  RecordingBuilder(const RecordingBuilder &) = delete;
  RecordingBuilder &operator=(const RecordingBuilder &) = delete;

  /** The recording. Nothing can be recorded after. */
  std::shared_ptr<Recording> finish() {
    openGroup();
    _groupStack.clear();
    return std::move(_recording);
  }

  /**
   * The cell to read an animated property from: the value with this ID, or
   * what it has under the key, as a T.
   */
  template <typename T>
  const ValueStore::Cell &animate(Prop<T> &prop, ValueStore::ValueID value,
                                  ValueStore::CellType type,
                                  const std::string *key = nullptr) {
    auto &group = openGroup();
    const auto &cell =
        resourcesOf(group).cells.template add<T>(value, type, key);
    prop.animate(cell.cell, cell.version);
    group.isAnimated = true;
    _recording->_cells.push_back(&cell);
    addValue(value);
    return cell;
  }

  /**
   * Adds the groups of these nodes, whole, and returns true. When some have
   * to be recorded, it adds none, sets their handles to 0 and returns false.
   */
  bool insert(const NodeStore &nodes, double *handles, size_t count) {
    auto &parent = openGroup();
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
      // group (see Recording::detachResources).
      _recording->_unused.insert(_recording->_unused.end(), groups.begin(),
                                 groups.end());
      return false;
    }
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

  /**
   * An object of the group being recorded that JS can change: whether it is
   * still as it was.
   */
  void addSource(GroupCommand::Source source) {
    auto &group = openGroup();
    resourcesOf(group).sources.push_back(std::move(source));
    group.hasSources = true;
  }

  /**
   * Adds a check of the animated values against the rest of a command, for
   * useCurrentValues(): a command whose properties depend on each other.
   */
  void addCheck(GroupCommand::Check check) {
    auto &checks = resourcesOf(openGroup()).checks;
    checks.push_back(std::move(check));
    _recording->_checks.push_back(&checks.back());
  }

  void pushCommand(std::shared_ptr<Command> command) {
    openGroup().children.push_back(std::move(command));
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
    auto *group = &openGroup();
    if (_groupStack.size() < 2) {
      return nullptr;
    }
    _groupStack.pop_back();
    group->recordedIn = _recording->_number;
    auto &parent = openGroup();
    parent.isAnimated |= group->isAnimated;
    parent.hasSources |= group->hasSources;
    orderChildren(group);
    return std::static_pointer_cast<GroupCommand>(parent.children.back());
  }

private:
  /** The group being recorded. */
  GroupCommand &openGroup() {
    if (_groupStack.empty()) {
      throw std::runtime_error("Nothing can be recorded after finish()");
    }
    return *_groupStack.back();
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
        ordered = ordered && Recording::zIndexOf(child, nullptr) == 0.0f;
      }
      if (!ordered) {
        std::stable_sort(
            children.begin() + start, children.begin() + end,
            [](const std::shared_ptr<Command> &a,
               const std::shared_ptr<Command> &b) {
              return Recording::zIndexOf(static_cast<GroupCommand *>(a.get()),
                                         nullptr) <
                     Recording::zIndexOf(static_cast<GroupCommand *>(b.get()),
                                         nullptr);
            });
      }
      start = end;
    }
  }

  GroupCommand::Resources &resourcesOf(GroupCommand &group) {
    if (group.resources == nullptr) {
      group.resources =
          std::make_unique<GroupCommand::Resources>(_recording->_store);
    }
    return *group.resources;
  }

  /** A group of another recording reads its values in this one too. */
  void addAnimated(GroupCommand &group) {
    group.recordedIn = _recording->_number;
    if (group.resources == nullptr) {
      return;
    }
    for (const auto *cell : group.resources->cells) {
      _recording->_cells.push_back(cell);
      addValue(cell->value);
    }
    for (const auto &check : group.resources->checks) {
      _recording->_checks.push_back(&check);
    }
  }

  void addValue(ValueStore::ValueID value) {
    if (_knownValues.insert(value).second) {
      _recording->_valueIDs.push_back(value);
    }
  }

  std::shared_ptr<Recording> _recording;
  // The groups being recorded, innermost last; none once finished.
  std::vector<GroupCommand *> _groupStack;
  std::unordered_set<ValueStore::ValueID> _knownValues;
};

} // namespace RNSkia
