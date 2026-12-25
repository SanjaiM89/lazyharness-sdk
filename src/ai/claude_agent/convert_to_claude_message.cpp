#include "ai/claude_agent/convert_to_claude_message.hpp"

#include <string>

#include "ai/claude_agent/fingerprint.hpp"
#include "util/base64.hpp"

namespace lazycode::ai::claude_agent::convert_to_claude_message {
namespace {

using lazycode::schema::Json;

Json textBlock(std::string text) { return Json{{"type", "text"}, {"text", std::move(text)}}; }

std::string base64(const prompt::FileData &data) {
  if (data.kind == prompt::FileData::Kind::Base64) return data.value;
  return lazycode::util::bytesToBase64(data.raw);
}

Json file(const prompt::Part &part) {
  const std::string &type = part.mediaType;
  if (type == "application/pdf") {
    if (part.data.kind == prompt::FileData::Kind::Url)
      return Json{{"type", "document"}, {"source", Json{{"type", "url"}, {"url", part.data.value}}}};
    return Json{{"type", "document"},
                {"source",
                 Json{{"type", "base64"}, {"media_type", type}, {"data", base64(part.data)}}}};
  }
  if (type == "image/png" || type == "image/jpeg" || type == "image/gif" || type == "image/webp") {
    if (part.data.kind == prompt::FileData::Kind::Url)
      return Json{{"type", "image"}, {"source", Json{{"type", "url"}, {"url", part.data.value}}}};
    return Json{{"type", "image"},
                {"source",
                 Json{{"type", "base64"}, {"media_type", type}, {"data", base64(part.data)}}}};
  }
  // Throwing here would fail every later turn too, because the file stays in
  // OpenCode's history.
  const std::string name = part.filename ? *part.filename + " (" + type + ")" : type;
  return textBlock("[" + name + " was left out: Claude Code cannot read this file type.]");
}

// Claude Code treats an image block in a user message as one the user just
// pasted: it saves a copy and adds an "[Image: source: ...]" line after the
// new prompt, so Claude takes an old image for a new attachment. An image
// inside a document block reaches Claude as it is.
Json past(const Json &block) {
  if (block.contains("type") && block["type"] == "image")
    return Json{{"type", "document"},
                {"source", Json{{"type", "content"}, {"content", Json::array({block})}}}};
  return block;
}

std::string orderedObject(const std::string &id, const std::string &name, const Json &value) {
  return "{\"id\":" + Json(id).dump() + ",\"name\":" + Json(name).dump() + ",\"input\":" + value.dump() + "}";
}

std::string orderedResult(const std::string &id, const std::string &name, const Json &value) {
  return "{\"id\":" + Json(id).dump() + ",\"name\":" + Json(name).dump() + ",\"output\":" + value.dump() + "}";
}

}  // namespace

std::vector<Json> content(const prompt::Prompt &value) {
  std::vector<Json> blocks;
  bool history = false;
  for (const auto &message : value) {
    if (message.role == prompt::Role::Assistant || message.role == prompt::Role::Tool) {
      history = true;
      break;
    }
  }
  for (const auto &message : value) {
    if (message.role == prompt::Role::System) continue;
    // OpenCode sends the files a tool returned as a user message after the
    // tool result.
    const std::string role = fingerprint::isToolMedia(message) ? "tool" : std::string(prompt::roleName(message.role));
    if (history) blocks.push_back(textBlock("<" + role + ">"));
    for (const auto &part : message.content) {
      using Type = prompt::Part::Type;
      if (part.type == Type::Text) {
        blocks.push_back(textBlock(part.text));
        continue;
      }
      if (part.type == Type::File) {
        Json block = history ? past(file(part)) : file(part);
        // An image block has no field for a name.
        if (block["type"] == "image" && part.filename) blocks.push_back(textBlock("Attached image: " + *part.filename));
        if (block["type"] == "document" && part.filename) block["title"] = *part.filename;
        blocks.push_back(std::move(block));
        continue;
      }
      if (part.type == Type::ToolCall) {
        blocks.push_back(textBlock("<tool-call>\n" + orderedObject(part.toolCallId, part.toolName, part.input) +
                                   "\n</tool-call>"));
        continue;
      }
      if (part.type == Type::ToolResult) {
        blocks.push_back(textBlock("<tool-result>\n" + orderedResult(part.toolCallId, part.toolName, part.output) +
                                   "\n</tool-result>"));
      }
    }
    if (history) blocks.push_back(textBlock("</" + role + ">"));
  }
  return blocks;
}

}  // namespace lazycode::ai::claude_agent::convert_to_claude_message
