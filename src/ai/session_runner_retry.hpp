#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "ai/model_retry.hpp"
#include "schema/agent.hpp"
#include "schema/model.hpp"
#include "schema/session_error.hpp"

namespace lazycode::ai::session_runner_retry {

struct Decision {
  bool retry = false;
  int attempt = 0;
  int64_t delay = 0;

  bool operator==(const Decision &) const = default;
};

struct RetryEventDecision {
  bool retry = false;
  std::optional<double> delay;

  bool operator==(const RetryEventDecision &) const = default;
};

struct RetryEvent {
  std::string sessionID;
  ::lazycode::schema::agent::ID agent;
  ::lazycode::schema::model::Ref model;
  ::lazycode::schema::session_error::Error error;
  int attempt = 0;
  RetryEventDecision decision;

  bool operator==(const RetryEvent &) const = default;
};

struct Input {
  model_retry::Error cause;
  ::lazycode::schema::session_error::Error error;
  ::lazycode::schema::agent::ID agent;
  ::lazycode::schema::model::Ref model;
  std::function<void(RetryEvent &)> hook = [](RetryEvent &) {};
  bool retry = false;
};

class Policy {
 public:
  Policy(std::string sessionID, model_retry::Policy retry);

  Decision decide(const Input &input);

 private:
  std::string sessionID_;
  model_retry::Policy retry_;
};

Policy policy(const std::string &sessionID);
Policy policy(const std::string &sessionID, model_retry::Policy retry);

}  // namespace lazycode::ai::session_runner_retry
