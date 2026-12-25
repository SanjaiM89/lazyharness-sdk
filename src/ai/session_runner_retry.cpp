#include "ai/session_runner_retry.hpp"

#include <cmath>

namespace lazycode::ai::session_runner_retry {

Policy::Policy(std::string sessionID, model_retry::Policy retry)
    : sessionID_(std::move(sessionID)), retry_(std::move(retry)) {}

Decision Policy::decide(const Input &input) {
  auto next = retry_.decide(input.cause, input.retry);
  if (!next) return Decision{false, 0, 0};
  RetryEvent event;
  event.sessionID = sessionID_;
  event.agent = input.agent;
  event.model = input.model;
  event.error = input.error;
  event.attempt = next->attempt;
  event.decision = next->retry
                        ? RetryEventDecision{true, static_cast<double>(next->delay)}
                        : RetryEventDecision{false, std::nullopt};
  input.hook(event);
  if (!event.decision.retry) return Decision{false, 0, 0};
  int64_t delay = next->delay;
  if (event.decision.delay && std::isfinite(*event.decision.delay) && *event.decision.delay >= 0) {
    delay = static_cast<int64_t>(std::ceil(*event.decision.delay));
  }
  return Decision{true, next->attempt, delay};
}

Policy policy(const std::string &sessionID) {
  return Policy(sessionID, model_retry::Policy(model_retry::Policy::defaultNow()));
}

Policy policy(const std::string &sessionID, model_retry::Policy retry) {
  return Policy(sessionID, std::move(retry));
}

}  // namespace lazycode::ai::session_runner_retry
