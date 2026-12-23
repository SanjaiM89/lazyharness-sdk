#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "schema/llm.hpp"

namespace lazycode::ai::schema {

using FinishReason = lazycode::schema::llm::FinishReason;

// Why a model call stopped: the normalized reason, a human-readable detail and
// the provider's raw finish reason.
struct FinishDetails {
  FinishReason reason = FinishReason::unknown;
  std::optional<std::string> detail;
  std::optional<std::string> raw;

  bool operator==(const FinishDetails &) const = default;
};

// What arrived before a call failed: the answer's text so far.
struct PartialResponse {
  std::string text;

  bool operator==(const PartialResponse &) const = default;
};

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::FinishDetails> {
  static lazycode::ai::schema::FinishDetails decode(const Json &value);
  static Json encode(const lazycode::ai::schema::FinishDetails &value);
};

template <>
struct Codec<lazycode::ai::schema::PartialResponse> {
  static lazycode::ai::schema::PartialResponse decode(const Json &value);
  static Json encode(const lazycode::ai::schema::PartialResponse &value);
};

}  // namespace lazycode::schema
