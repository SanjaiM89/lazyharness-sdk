#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::llm {

enum class FinishReason { stop, length, tool_calls, content_filter, error, unknown };

std::string_view toString(FinishReason reason);
std::optional<FinishReason> finishReasonFromString(std::string_view value);

}  // namespace lazycode::schema::llm

namespace lazycode::schema {

template <>
struct Codec<llm::FinishReason> {
  static llm::FinishReason decode(const Json &value);
  static Json encode(llm::FinishReason value);
};

}  // namespace lazycode::schema
