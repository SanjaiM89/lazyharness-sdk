#include "ai/claude_agent/tools/result.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "ai/claude_agent/convert_to_claude_message.hpp"
#include "ai/claude_agent/fingerprint.hpp"
#include "schema/provider.hpp"

namespace lazycode::ai::claude_agent::tools::result {
namespace {

using lazycode::schema::Json;

std::string textValue(const Json &output) {
  if (!output.is_object()) return "";
  const auto found = output.find("value");
  if (found == output.end()) return "";
  if (found->is_string()) return found->get<std::string>();
  return found->dump();
}

prompt::Part fileFromData(const Json &part, const std::string &mediaType, const Json &data) {
  std::optional<std::string> filename;
  if (const auto found = part.find("filename"); found != part.end() && found->is_string()) {
    filename = found->get<std::string>();
  }
  if (data.is_string()) {
    return prompt::filePart(mediaType, prompt::FileData::base64(data.get<std::string>()), filename);
  }
  if (data.is_array()) {
    std::vector<uint8_t> bytes;
    bytes.reserve(data.size());
    for (const auto &byte : data) bytes.push_back(static_cast<uint8_t>(byte.get<int>()));
    return prompt::filePart(mediaType, prompt::FileData::bytes(std::move(bytes)), filename);
  }
  return prompt::filePart(mediaType, prompt::FileData::base64(""), filename);
}

bool flagTrue(const prompt::Part &part, std::string_view name) {
  if (!part.providerOptions || !part.providerOptions->is_object()) return false;
  const auto provider = part.providerOptions->find(std::string(lazycode::schema::provider::ids::claudeAgent));
  if (provider == part.providerOptions->end() || !provider->is_object()) return false;
  const auto flag = provider->find(std::string(name));
  return flag != provider->end() && flag->is_boolean() && flag->get<bool>();
}

}  // namespace

Result convert(const Json &output, const std::vector<prompt::Part> &files, bool failed) {
  std::vector<prompt::Part> parts;
  const std::string type = output.is_object() && output.contains("type") && output["type"].is_string()
                               ? output["type"].get<std::string>()
                               : "";
  if (type == "text" || type == "error-text") {
    parts.push_back(prompt::textPart(textValue(output)));
  } else if (type == "json" || type == "error-json") {
    const auto found = output.find("value");
    parts.push_back(prompt::textPart(found == output.end() ? std::string("null") : found->dump()));
  } else if (type == "execution-denied") {
    std::string reason = "Tool execution was denied by the user.";
    if (const auto found = output.find("reason"); found != output.end() && found->is_string()) {
      reason = found->get<std::string>();
    }
    parts.push_back(prompt::textPart(std::move(reason)));
  } else if (type == "content") {
    const auto value = output.find("value");
    if (value != output.end() && value->is_array()) {
      for (const auto &part : *value) {
        const std::string partType =
            part.is_object() && part.contains("type") && part["type"].is_string()
                ? part["type"].get<std::string>()
                : "";
        if (partType == "text") {
          std::string text;
          if (const auto found = part.find("text"); found != part.end() && found->is_string()) {
            text = found->get<std::string>();
          }
          parts.push_back(prompt::textPart(std::move(text)));
          continue;
        }
        if (partType == "image-data" || partType == "file-data") {
          std::string mediaType;
          if (const auto found = part.find("mediaType"); found != part.end() && found->is_string()) {
            mediaType = found->get<std::string>();
          }
          const auto data = part.find("data");
          parts.push_back(fileFromData(part, mediaType, data == part.end() ? Json(nullptr) : *data));
          continue;
        }
        if (partType == "image-url") {
          // Only picks an image block. URL images are sent without a media type.
          std::string url;
          if (const auto found = part.find("url"); found != part.end() && found->is_string()) {
            url = found->get<std::string>();
          }
          parts.push_back(prompt::filePart("image/png", prompt::FileData::url(std::move(url))));
          continue;
        }
        throw std::runtime_error("Claude Code does not support " + partType + " tool output");
      }
    }
  }
  parts.insert(parts.end(), files.begin(), files.end());

  prompt::Prompt prompt;
  prompt::Message message;
  message.role = prompt::Role::User;
  message.content = std::move(parts);
  prompt.push_back(std::move(message));
  const std::vector<Json> content = convert_to_claude_message::content(prompt);

  const bool isError = failed || type == "error-text" || type == "error-json" || type == "execution-denied";
  Json mcpContent = Json::array();
  bool replace = false;
  for (const auto &block : content) {
    const std::string blockType =
        block.is_object() && block.contains("type") && block["type"].is_string()
            ? block["type"].get<std::string>()
            : "";
    if (blockType == "text") {
      mcpContent.push_back(Json{{"type", "text"}, {"text", block.value("text", "")}});
      continue;
    }
    if (blockType == "image" && block.contains("source") && block["source"].is_object() &&
        block["source"].value("type", "") == "base64") {
      mcpContent.push_back(Json{{"type", "image"},
                                {"mimeType", block["source"].value("media_type", "")},
                                {"data", block["source"].value("data", "")}});
      continue;
    }
    replace = true;
    mcpContent.push_back(Json{{"type", "text"}, {"text", "Attached document or image follows."}});
  }

  Result out;
  out.mcp = Json{{"content", std::move(mcpContent)}, {"isError", isError}};
  if (replace) out.replacement = content;
  return out;
}

Collected collect(const prompt::Prompt &value, std::size_t start) {
  Collected out;
  out.end = start;
  if (start > value.size()) return out;

  prompt::Prompt tail(value.begin() + static_cast<std::ptrdiff_t>(start), value.end());
  for (const auto &group : fingerprint::groups(tail)) {
    if (group.role != "tool") break;
    std::vector<const prompt::Part *> toolParts;
    std::vector<prompt::Part> files;
    for (std::size_t index = start + group.start; index < start + group.end && index < value.size(); ++index) {
      const auto &message = value[index];
      if (message.role == prompt::Role::Tool) {
        for (const auto &part : message.content) {
          if (part.type == prompt::Part::Type::ToolResult) toolParts.push_back(&part);
        }
      }
      if (message.role == prompt::Role::User) {
        for (const auto &part : message.content) {
          if (part.type == prompt::Part::Type::File) files.push_back(part);
        }
      }
    }
    // OpenCode puts the group's media in a following user message; attach it
    // to the group's last result.
    for (std::size_t index = 0; index < toolParts.size(); ++index) {
      const prompt::Part &tool = *toolParts[index];
      if (flagTrue(tool, "toolAborted")) out.aborted = true;
      const bool isLast = index == toolParts.size() - 1;
      out.results[tool.toolCallId] =
          convert(tool.output, isLast ? files : std::vector<prompt::Part>{}, flagTrue(tool, "toolError"));
    }
    out.end = start + group.end;
  }
  return out;
}

}  // namespace lazycode::ai::claude_agent::tools::result
