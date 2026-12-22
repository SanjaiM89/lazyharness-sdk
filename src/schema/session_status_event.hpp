#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::session_status_event {

struct Idle {
  bool operator==(const Idle &) const = default;
};

struct Busy {
  bool operator==(const Busy &) const = default;
};

struct Action {
  std::string reason;
  std::string provider;
  std::string title;
  std::string message;
  std::string label;
  std::optional<std::string> link;

  bool operator==(const Action &) const = default;
};

struct Retry {
  int64_t attempt = 0;
  std::string message;
  std::optional<Action> action;
  int64_t next = 0;

  bool operator==(const Retry &) const = default;
};

using Info = std::variant<Idle, Retry, Busy>;

namespace events {

const event::Definition &Status();
// Deprecated.
const event::Definition &IdleEvent();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::session_status_event

namespace lazycode::schema {

template <>
struct Codec<session_status_event::Info> {
  static session_status_event::Info decode(const Json &value);
  static Json encode(const session_status_event::Info &value);
};

}  // namespace lazycode::schema
