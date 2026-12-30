#include "schema/worktree_strategies.hpp"

#include <utility>

#include "util/media.hpp"

namespace lazycode::schema::worktree::strategies {

Service make(const std::string &globalData, const std::string &projectID,
             const worktree::AbsolutePath &locationDirectory, Strategy git) {
  const std::string prefix = projectID.substr(0, 6);
  const std::string defaultDirectory =
      util::media::PathFlavor(false).join({globalData, "worktree", prefix});

  State::Options options;
  options.name = "worktree";
  options.initial = [defaultDirectory, git]() {
    Snapshot value;
    value.directory = defaultDirectory;
    value.strategies.emplace(git.id, git);
    value.selected = git.id;
    return value;
  };
  options.editor = [](Snapshot &value) {
    Editor editor;
    editor.configure = [&value](const worktree::AbsolutePath &directory) { value.directory = directory; };
    editor.add = [&value](const Strategy &strategy) {
      value.strategies.erase(strategy.id);
      value.strategies.emplace(strategy.id, strategy);
      value.selected = strategy.id;
    };
    return editor;
  };

  return Service{locationDirectory, State(std::move(options))};
}

}  // namespace lazycode::schema::worktree::strategies
