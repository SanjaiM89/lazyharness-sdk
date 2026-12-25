#include "util/session_runner_reach.hpp"

namespace lazycode::util::session_runner_reach {

session_inbox_plan::Reach reach(const Position &at, bool entering, Promotable promotable) {
  if (at.tag == Position::Tag::Continue) {
    return entering ? session_inbox_plan::Reach::control : session_inbox_plan::Reach::steer;
  }
  return promotable == Promotable::steer ? session_inbox_plan::Reach::control : session_inbox_plan::Reach::input;
}

}  // namespace lazycode::util::session_runner_reach
