#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/rpc.hpp"

namespace lazycode::schema::goal {

enum class Status { active, paused, complete };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

struct State {
  std::string id;
  std::string objective;
  Status status = Status::active;
  // Why the goal last changed: the reviewer's reason, or what paused it.
  std::optional<std::string> reason;
  // Continuations sent since the goal was set or last resumed.
  double rounds = 0;
  // A backstop for loops that stall detection misses.
  double maxRounds = 0;
  // Rounds in a row without progress.
  std::optional<double> stalls;
  // The server process that armed the goal.
  std::string boot;
  double updatedAt = 0;

  bool operator==(const State &) const = default;
};

struct GetInput {
  std::string sessionID;

  bool operator==(const GetInput &) const = default;
};

struct ChangedEvent {
  std::string sessionID;
  std::optional<State> goal;

  bool operator==(const ChangedEvent &) const = default;
};

// The /goal plugin's RPC: clients read a Session's goal with get and keep it
// current from changed.
const rpc::Definition &definition();

}  // namespace lazycode::schema::goal

namespace lazycode::schema {

template <>
struct Codec<goal::Status> {
  static goal::Status decode(const Json &value);
  static Json encode(goal::Status value);
};

template <>
struct Codec<goal::State> {
  static goal::State decode(const Json &value);
  static Json encode(const goal::State &value);
};

template <>
struct Codec<goal::GetInput> {
  static goal::GetInput decode(const Json &value);
  static Json encode(const goal::GetInput &value);
};

template <>
struct Codec<goal::ChangedEvent> {
  static goal::ChangedEvent decode(const Json &value);
  static Json encode(const goal::ChangedEvent &value);
};

}  // namespace lazycode::schema
