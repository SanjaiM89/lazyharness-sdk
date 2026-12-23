#pragma once

#include <functional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "ai/schema/messages.hpp"

namespace lazycode::ai::protocols::utils::mistral_tool_id {

// Tool-call ids Mistral accepts: exactly nine alphanumerics.
bool valid(const std::string &id);

// A nine-character alphanumeric id derived from a value.
std::string hash(const std::string &value);

// The projection over a history's ids: valid ids are kept, invalid ones get a
// stable hash that never collides with an id already in the history (valid ids
// are reserved before any history is projected, including ids encountered
// later).
std::function<std::string(const std::string &)> idNormalizer(const std::vector<std::string> &ids);

// Normalizes the ids of every tool-call and tool-result part of a request.
template <class Request>
std::function<std::string(const std::string &)> normalizer(const Request &request) {
  std::vector<std::string> ids;
  for (const auto &message : request.messages) {
    for (const auto &part : message.content) {
      std::visit(
          [&ids](const auto &item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, lazycode::ai::schema::ToolCallPart> ||
                          std::is_same_v<T, lazycode::ai::schema::ToolResultPart>) {
              ids.push_back(item.id);
            }
          },
          part);
    }
  }
  return idNormalizer(ids);
}

}  // namespace lazycode::ai::protocols::utils::mistral_tool_id
