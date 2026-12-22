#include "schema/llm.hpp"

namespace lazycode::schema::llm {

std::string_view toString(FinishReason reason) {
  switch (reason) {
    case FinishReason::stop: return "stop";
    case FinishReason::length: return "length";
    case FinishReason::tool_calls: return "tool-calls";
    case FinishReason::content_filter: return "content-filter";
    case FinishReason::error: return "error";
    case FinishReason::unknown: return "unknown";
  }
  return "unknown";
}

std::optional<FinishReason> finishReasonFromString(std::string_view value) {
  if (value == "stop") return FinishReason::stop;
  if (value == "length") return FinishReason::length;
  if (value == "tool-calls") return FinishReason::tool_calls;
  if (value == "content-filter") return FinishReason::content_filter;
  if (value == "error") return FinishReason::error;
  if (value == "unknown") return FinishReason::unknown;
  return std::nullopt;
}

}  // namespace lazycode::schema::llm

namespace lazycode::schema {

llm::FinishReason Codec<llm::FinishReason>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = llm::finishReasonFromString(text);
  if (!parsed) detail::mismatch("a finish reason", value);
  return *parsed;
}

Json Codec<llm::FinishReason>::encode(llm::FinishReason value) { return std::string(llm::toString(value)); }

}  // namespace lazycode::schema
