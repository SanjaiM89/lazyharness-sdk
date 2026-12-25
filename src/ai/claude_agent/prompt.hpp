#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::prompt {

enum class Role { System, User, Assistant, Tool };

std::string_view roleName(Role role);

// The data a LanguageModelV3 file part carries: inline bytes, base64 text, or
// a URL. The three forms are kept distinct because a tool image's bytes and
// its already-encoded base64 hash the same.
struct FileData {
  enum class Kind { Base64, Bytes, Url };

  Kind kind = Kind::Base64;
  std::string value;
  std::vector<uint8_t> raw;

  static FileData base64(std::string data) {
    FileData out;
    out.kind = Kind::Base64;
    out.value = std::move(data);
    return out;
  }
  static FileData bytes(std::vector<uint8_t> data) {
    FileData out;
    out.kind = Kind::Bytes;
    out.raw = std::move(data);
    return out;
  }
  static FileData url(std::string href) {
    FileData out;
    out.kind = Kind::Url;
    out.value = std::move(href);
    return out;
  }
};

struct Part {
  enum class Type { Text, Reasoning, File, ToolCall, ToolResult };

  Type type = Type::Text;
  // Text and reasoning parts.
  std::string text;
  // File parts.
  std::string mediaType;
  FileData data;
  std::optional<std::string> filename;
  // Tool call and result parts.
  std::string toolCallId;
  std::string toolName;
  lazycode::schema::Json input;
  lazycode::schema::Json output;
  // Provider-specific flags carried on a tool-result part.
  std::optional<lazycode::schema::Json> providerOptions;
};

struct Message {
  Role role = Role::User;
  std::vector<Part> content;
};

using Prompt = std::vector<Message>;

Part textPart(std::string text);
Part reasoningPart(std::string text);
Part filePart(std::string mediaType, FileData data, std::optional<std::string> filename = std::nullopt);
Part toolCallPart(std::string toolCallId, std::string toolName, lazycode::schema::Json input);
Part toolResultPart(std::string toolCallId, std::string toolName, lazycode::schema::Json output);

Message system(std::string text);
Message user(std::string text);
Message assistant(std::string text);
Message tool(std::vector<Part> content);

}  // namespace lazycode::ai::claude_agent::prompt
