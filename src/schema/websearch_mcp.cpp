#include "schema/websearch_mcp.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazycode::schema::websearch_mcp {

namespace {

bool asciiSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && asciiSpace(value[begin])) ++begin;
  while (end > begin && asciiSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

std::optional<Extracted> parsePayload(std::string_view payload) {
  const std::string trimmed = trim(payload);
  if (trimmed.empty() || trimmed.front() != '{') return std::nullopt;
  const Json message = Json::parse(trimmed.begin(), trimmed.end(), nullptr, false);
  if (message.is_discarded() || !message.is_object()) return std::nullopt;
  if (!message.contains("id") || message.contains("method")) return std::nullopt;

  if (message.contains("error") && message["error"].is_object()) {
    const Json &error = message["error"];
    std::string text = "MCP request failed";
    if (error.contains("message") && error["message"].is_string()) text = error["message"].get<std::string>();
    return Failure{std::move(text)};
  }
  if (!message.contains("result")) return std::nullopt;
  return Extracted{message["result"]};
}

// Feeds body + "\n\n" through an SSE parser and returns the first parsed
// response, matching Effect's parser dispatch.
std::optional<Extracted> parseSse(std::string_view body) {
  std::string input(body);
  input += "\n\n";

  std::optional<Extracted> response;
  std::string data;
  bool hasData = false;

  auto dispatch = [&]() {
    if (hasData && !response) {
      auto parsed = parsePayload(data);
      if (parsed) response = std::move(parsed);
    }
    data.clear();
    hasData = false;
  };

  auto processLine = [&](std::string_view line) {
    if (line.empty()) {
      dispatch();
      return;
    }
    if (line.front() == ':') return;
    const size_t colon = line.find(':');
    const std::string_view field = colon == std::string_view::npos ? line : line.substr(0, colon);
    std::string_view value = colon == std::string_view::npos ? std::string_view() : line.substr(colon + 1);
    if (!value.empty() && value.front() == ' ') value.remove_prefix(1);
    if (field != "data") return;
    if (hasData) data += '\n';
    data += value;
    hasData = true;
  };

  size_t start = 0;
  size_t index = 0;
  while (index <= input.size()) {
    if (index == input.size()) {
      if (start < index) processLine(std::string_view(input).substr(start, index - start));
      break;
    }
    const char c = input[index];
    if (c == '\n' || c == '\r') {
      processLine(std::string_view(input).substr(start, index - start));
      if (c == '\r' && index + 1 < input.size() && input[index + 1] == '\n') ++index;
      start = index + 1;
    }
    ++index;
  }
  return response;
}

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

}  // namespace

std::optional<Extracted> extractResult(std::string_view body) {
  if (auto direct = parsePayload(body)) return direct;
  return parseSse(body);
}

ToolStatus decodeToolStatus(const Json &result) {
  if (!result.is_object()) fail("", "expected object, got " + std::string(result.type_name()));
  ToolStatus out;
  if (result.contains("isError")) {
    if (!result["isError"].is_boolean()) fail("isError", "expected boolean");
    out.isError = result["isError"].get<bool>();
  }
  if (result.contains("content")) {
    if (!result["content"].is_array()) fail("content", "expected array");
    std::vector<ToolContent> items;
    for (size_t index = 0; index < result["content"].size(); ++index) {
      const Json &entry = result["content"][index];
      const std::string path = "content." + std::to_string(index);
      if (!entry.is_object()) fail(path, "expected object");
      ToolContent item;
      if (entry.contains("text")) {
        if (!entry["text"].is_string()) fail(path + ".text", "expected string");
        item.text = entry["text"].get<std::string>();
      }
      items.push_back(std::move(item));
    }
    out.content = std::move(items);
  }
  return out;
}

std::optional<std::string> toolErrorMessage(std::string_view tool, const ToolStatus &status) {
  if (!status.isError || !*status.isError) return std::nullopt;
  std::string message;
  if (status.content) {
    bool first = true;
    for (const ToolContent &item : *status.content) {
      if (!item.text || item.text->empty()) continue;
      if (!first) message += '\n';
      first = false;
      message += *item.text;
    }
  }
  if (message.empty()) message = std::string(tool) + " returned an error";
  return message;
}

Json callBody(std::string_view tool, const Json &arguments) {
  return Json{{"jsonrpc", "2.0"},
              {"id", 1},
              {"method", "tools/call"},
              {"params", Json{{"name", std::string(tool)}, {"arguments", arguments}}}};
}

std::string bodyTooLargeMessage(std::string_view label) {
  return std::string(label) + " response exceeded " + std::to_string(MAX_RESPONSE_BYTES) + " bytes";
}

std::string timeoutMessage(std::string_view label) { return std::string(label) + " request timed out"; }

}  // namespace lazycode::schema::websearch_mcp

namespace lazycode::schema {

websearch_mcp::ToolError Codec<websearch_mcp::ToolError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != "WebSearchMcp.ToolError") fields.fail("_tag", "unexpected tag");
  websearch_mcp::ToolError out;
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<websearch_mcp::ToolError>::encode(const websearch_mcp::ToolError &value) {
  return Json{{"_tag", "WebSearchMcp.ToolError"}, {"message", value.message}};
}

}  // namespace lazycode::schema
