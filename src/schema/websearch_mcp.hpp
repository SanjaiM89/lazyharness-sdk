#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::websearch_mcp {

inline constexpr std::size_t MAX_RESPONSE_BYTES = 256 * 1024;
inline constexpr std::string_view DEFAULT_ACCEPT = "application/json, text/event-stream";

// MCP servers report tool failures, such as an exhausted keyless quota, as a
// 200 response with `isError`.
struct ToolError {
  static constexpr std::string_view type = "WebSearchMcp.ToolError";

  std::string message;

  bool operator==(const ToolError &) const = default;
};

struct ToolContent {
  std::optional<std::string> text;

  bool operator==(const ToolContent &) const = default;
};

struct ToolStatus {
  std::optional<bool> isError;
  std::optional<std::vector<ToolContent>> content;

  bool operator==(const ToolStatus &) const = default;
};

struct Failure {
  std::string message;

  bool operator==(const Failure &) const = default;
};

using Extracted = std::variant<Json, Failure>;

// Extracts the JSON-RPC response from a JSON body or server-sent event stream.
// Notifications and requests ahead of the response are skipped; MCP error
// objects become a Failure. Returns nullopt when no response is found.
std::optional<Extracted> extractResult(std::string_view body);

// Decodes the optional tool status fields from an extracted result. Throws
// schema::DecodeFailure when the shape does not match.
ToolStatus decodeToolStatus(const Json &result);

// The error text for a tool result with `isError` set; nullopt otherwise.
std::optional<std::string> toolErrorMessage(std::string_view tool, const ToolStatus &status);

// The JSON-RPC `tools/call` body posted to an MCP server.
Json callBody(std::string_view tool, const Json &arguments);

std::string bodyTooLargeMessage(std::string_view label);
std::string timeoutMessage(std::string_view label);

}  // namespace lazycode::schema::websearch_mcp

namespace lazycode::schema {

template <>
struct Codec<websearch_mcp::ToolError> {
  static websearch_mcp::ToolError decode(const Json &value);
  static Json encode(const websearch_mcp::ToolError &value);
};

}  // namespace lazycode::schema
