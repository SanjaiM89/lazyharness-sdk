#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/state.hpp"
#include "schema/worktree.hpp"
#include "util/result.hpp"

namespace lazycode::schema::worktree::strategies {

struct CreateInput {
  worktree::AbsolutePath sourceDirectory;
  worktree::AbsolutePath directory;
  std::optional<std::string> branch;
};

struct RemoveInput {
  worktree::AbsolutePath directory;
  bool force = false;
};

struct Strategy {
  worktree::StrategyID id;
  std::function<Result<worktree::Info, Json>(const CreateInput &)> create;
  std::function<Result<void, Json>(const RemoveInput &)> remove;
  std::function<Result<std::vector<worktree::ListEntry>, Json>(const worktree::AbsolutePath &)> list;
};

struct Editor {
  std::function<void(const Strategy &)> add;
  std::function<void(const worktree::AbsolutePath &)> configure;
};

struct Snapshot {
  worktree::AbsolutePath directory;
  std::map<worktree::StrategyID, Strategy> strategies;
  worktree::StrategyID selected;
};

using State = state::Interface<Snapshot, Editor>;

struct Service {
  worktree::AbsolutePath directory;
  State state;

  Snapshot get() const { return *state.get(); }
  state::Registration transform(std::function<void(Editor &)> update,
                                state::Registration *out = nullptr) const {
    return state.transform(std::move(update), out);
  }
  void invalidate() const { state.invalidate(); }
  std::uint64_t revision() const { return state.revision(); }
  void reload() const { state.reload(); }
};

// Builds the worktree strategy state. `globalData` is the server's global data
// directory; the default state directory is
// `<globalData>/worktree/<project-id-prefix>` using the first six characters of
// the project ID. `locationDirectory` is the service-facing directory and is
// exposed separately from the editable state directory.
Service make(const std::string &globalData, const std::string &projectID,
             const worktree::AbsolutePath &locationDirectory, Strategy git);

}  // namespace lazycode::schema::worktree::strategies
