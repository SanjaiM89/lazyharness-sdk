#pragma once

#include "util/session_inbox_plan.hpp"

namespace lazycode::util::session_runner_reach {

enum class Promotable { input, steer };

struct Position {
  enum class Tag { Fresh, Continue, BetweenTurns };

  Tag tag = Tag::Fresh;
  bool forced = false;
  int step = 0;

  static Position fresh(bool forced = false) { return Position{Tag::Fresh, forced, 0}; }
  static Position continued(int step) { return Position{Tag::Continue, false, step}; }
  static Position betweenTurns() { return Position{Tag::BetweenTurns, false, 0}; }

  bool operator==(const Position &) const = default;
};

session_inbox_plan::Reach reach(const Position &at, bool entering, Promotable promotable);

}  // namespace lazycode::util::session_runner_reach
