#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::event_log {

// Replay-to-live boundary marker for a durable log read: the reader holds every
// event committed at or below this watermark. seq is absent when the captured
// watermark is empty.
struct Synced {
  std::string aggregateID;
  std::optional<int64_t> seq;

  bool operator==(const Synced &) const = default;
};

}  // namespace lazycode::schema::event_log

namespace lazycode::schema {

template <>
struct Codec<event_log::Synced> {
  static event_log::Synced decode(const Json &value);
  static Json encode(const event_log::Synced &value);
};

}  // namespace lazycode::schema
