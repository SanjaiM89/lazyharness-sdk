#include "ai/protocols/anthropic_messages.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/effort_updates.hpp"
#include "ai/media.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/protocols/utils/claude_model.hpp"
#include "ai/schema/messages.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"
#include "util/base64.hpp"

namespace lazycode::ai::protocols::anthropic_messages {

namespace {

using CacheControl = utils::cache::CacheControl;

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}



std::string lowercased(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

std::string baseURLOf(const route::Request &request) {
  if (!request.model.language || !request.model.language->api.host.baseURL) return "";
  return std::visit(
      [&request](const auto &value) -> std::string {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, std::string>) return value;
        else return value(request.model.id).value_or("");
      },
      *request.model.language->api.host.baseURL);
}

std::string metadataKeyOf(const route::Request &request) {
  if (request.model.language && request.model.language->api.host.metadataKey)
    return *request.model.language->api.host.metadataKey;
  return request.model.provider;
}

// --- cache ------------------------------------------------------------------

std::optional<Json> cacheControl(utils::cache::Breakpoints &breakpoints,
                                 const std::optional<schema::CacheHint> &cache) {
  if (!cache || (cache->type != "ephemeral" && cache->type != "persistent")) return std::nullopt;
  if (!utils::cache::take(breakpoints)) return std::nullopt;
  Json out{{"type", "ephemeral"}};
  if (cache->ttl) out["ttl"] = *cache->ttl;
  return out;
}

// --- tools ------------------------------------------------------------------

Json lowerTool(utils::cache::Breakpoints &breakpoints, const schema::ToolDefinition &tool) {
  Json out{{"name", tool.name}, {"description", tool.description}, {"input_schema", tool.inputSchema}};
  if (auto control = cacheControl(breakpoints, tool.cache)) out["cache_control"] = std::move(*control);
  return out;
}

Json lowerToolChoice(const schema::ToolChoice &toolChoice) {
  const auto parallel = [&](Json value) {
    if (toolChoice.disableParallelToolUse)
      value["disable_parallel_tool_use"] = *toolChoice.disableParallelToolUse;
    return value;
  };
  return shared::matchToolChoice<Json>(
      toolChoice, [&]() { return parallel(Json{{"type", "auto"}}); },
      []() { return Json{{"type", "none"}}; },
      [&]() { return parallel(Json{{"type", "any"}}); },
      [&](const std::string &name) { return parallel(Json{{"type", "tool"}, {"name", name}}); });
}

std::string scrubToolCallID(const std::string &id) {
  static const std::regex invalid("[^a-zA-Z0-9_-]");
  return std::regex_replace(id, invalid, "_");
}

Json lowerToolCall(const schema::ToolCallPart &part, utils::cache::Breakpoints &breakpoints) {
  Json out{{"type", "tool_use"}, {"id", scrubToolCallID(part.id)}, {"name", part.name}, {"input", part.input}};
  if (auto control = cacheControl(breakpoints, part.cache)) out["cache_control"] = std::move(*control);
  return out;
}

Json lowerServerToolCall(const schema::ToolCallPart &part) {
  return Json{{"type", "server_tool_use"},
              {"id", scrubToolCallID(part.id)},
              {"name", part.name},
              {"input", part.input}};
}

// Server tool result blocks are typed by name; extend this list when new
// server tools land. The block content round-trips as-is.
std::optional<std::string> serverToolResultType(const std::string &name) {
  if (name == "web_search") return "web_search_tool_result";
  if (name == "code_execution") return "code_execution_tool_result";
  if (name == "web_fetch") return "web_fetch_tool_result";
  return std::nullopt;
}

Json resultValueJson(const schema::ToolResultValue &result) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, schema::ToolResultContent>) {
          Json out = Json::array();
          for (const auto &entry : item.value)
            out.push_back(lazycode::schema::encode<lazycode::schema::tool::Content>(entry));
          return out;
        } else {
          return item.value;
        }
      },
      result);
}

lazycode::Result<Json, schema::AIError> lowerServerToolResult(const schema::ToolResultPart &part,
                                                              const std::string &metadataKey) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const auto wireType = serverToolResultType(part.name);
  if (!wireType)
    return Outcome::err(shared::invalidRequest(
        "Anthropic Messages does not know how to round-trip server tool result for " + part.name));
  // Prefer the provider-owned replay payload; fall back to the result value
  // for histories constructed directly from provider events.
  Json payload;
  if (part.native) {
    const Json *entry = member(*part.native, metadataKey.c_str());
    if (entry != nullptr) {
      const Json *result = member(*entry, "result");
      if (result != nullptr && !result->is_null()) payload = *result;
    }
  }
  if (payload.is_null()) payload = resultValueJson(part.result);
  return Outcome::ok(Json{
      {"type", *wireType}, {"tool_use_id", scrubToolCallID(part.id)}, {"content", std::move(payload)}});
}

// Per-part Anthropic block fields, read from `native[metadataKey]` with
// Anthropic's wire names.
struct MediaOptions {
  std::optional<std::string> fileID;
  std::optional<std::string> title;
  std::optional<std::string> context;
  std::optional<Json> citations;
  std::optional<Json> transformations;

  bool operator==(const MediaOptions &) const = default;
};

lazycode::Result<MediaOptions, schema::AIError> decodeMediaOptions(const Json &input) {
  using Outcome = lazycode::Result<MediaOptions, schema::AIError>;
  try {
    lazycode::schema::ObjectDecoder fields(input);
    MediaOptions out;
    out.fileID = fields.optional<std::string>("file_id");
    out.title = fields.optional<std::string>("title");
    out.context = fields.optional<std::string>("context");
    if (fields.has("citations")) {
      lazycode::schema::ObjectDecoder citations(fields.required<Json>("citations"));
      citations.required<bool>("enabled");
      out.citations = citations.value();
    }
    if (fields.has("transformations")) {
      lazycode::schema::ObjectDecoder transformations(fields.required<Json>("transformations"));
      const auto oversized = transformations.optional<std::string>("oversized_image");
      if (oversized && *oversized != "downsize" && *oversized != "error")
        transformations.fail("oversized_image", "expected downsize or error");
      out.transformations = transformations.value();
    }
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

bool isHttpUrl(const std::string &value) {
  const std::string trimmed = [&] {
    const auto begin = value.find_first_not_of(" \t\n\r");
    if (begin == std::string::npos) return std::string();
    const auto end = value.find_last_not_of(" \t\n\r");
    return value.substr(begin, end - begin + 1);
  }();
  static const std::regex pattern("^https?://", std::regex::icase);
  return std::regex_search(trimmed, pattern);
}

lazycode::Result<Json, schema::AIError> lowerMedia(const schema::MediaPart &part, const route::Request &request,
                                                   std::optional<utils::cache::Breakpoints *> breakpoints) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const std::string mime = lowercased(part.media.mediaType);
  const std::optional<Json> cacheControlValue =
      breakpoints ? cacheControl(**breakpoints, part.cache) : std::nullopt;
  const auto withCache = [&](Json block) {
    if (cacheControlValue) block["cache_control"] = *cacheControlValue;
    return block;
  };

  if (mime.rfind("video/", 0) == 0) {
    Json source;
    if (const auto inlineMedia = part.media.inline_()) {
      source = Json{{"type", "base64"}, {"media_type", mime}, {"data", inlineMedia->base64}};
    } else {
      auto reference = shared::mediaReference(part.media, request.model.provider, "Messages video");
      if (!reference) return Outcome::err(reference.error());
      if (reference.value().type == "ref" && reference.value().value.find("://") == std::string::npos)
        source = Json{{"type", "file"}, {"file_id", reference.value().value}};
      else
        source = Json{{"type", "url"}, {"url", reference.value().value}};
    }
    return Outcome::ok(withCache(Json{{"type", "video"}, {"source", std::move(source)}}));
  }

  const std::string metadataKey = metadataKeyOf(request);
  Json rawOptions = Json::object();
  if (part.native) {
    const Json *entry = member(*part.native, metadataKey.c_str());
    if (entry != nullptr && entry->is_object()) rawOptions = *entry;
  }
  auto decodedOptions = decodeMediaOptions(rawOptions);
  if (!decodedOptions) return Outcome::err(decodedOptions.error());
  const MediaOptions &options = decodedOptions.value();

  const auto image = [&](Json source) {
    Json block{{"type", "image"}, {"source", std::move(source)}};
    if (cacheControlValue) block["cache_control"] = *cacheControlValue;
    if (options.transformations) block["transformations"] = *options.transformations;
    return block;
  };
  const auto document = [&](Json source) {
    Json block{{"type", "document"}, {"source", std::move(source)}};
    if (cacheControlValue) block["cache_control"] = *cacheControlValue;
    const std::optional<std::string> title = options.title ? options.title : part.filename;
    if (title) block["title"] = *title;
    if (options.context) block["context"] = *options.context;
    if (options.citations) block["citations"] = *options.citations;
    return block;
  };

  if (options.fileID) {
    const Json source{{"type", "file"}, {"file_id", *options.fileID}};
    if (mime.rfind("image/", 0) == 0) return Outcome::ok(image(source));
    return Outcome::ok(document(source));
  }

  const auto rawString = shared::mediaUrl(part.media);
  if (rawString && isHttpUrl(*rawString)) {
    if (mime.rfind("image/", 0) == 0) return Outcome::ok(image(Json{{"type", "url"}, {"url", *rawString}}));
    if (mime == "application/pdf") return Outcome::ok(document(Json{{"type", "url"}, {"url", *rawString}}));
  }

  auto inlineMedia = shared::requireInlineMedia("Anthropic Messages", part.media);
  if (!inlineMedia) return Outcome::err(inlineMedia.error());
  const media::Inline &media = inlineMedia.value();

  if (mime == "text/plain") {
    const auto bytes = lazycode::util::base64ToBytes(media.base64);
    return Outcome::ok(document(Json{{"type", "text"},
                                     {"media_type", "text/plain"},
                                     {"data", std::string(bytes.begin(), bytes.end())}}));
  }
  if (media.mediaType == "application/pdf")
    return Outcome::ok(document(Json{{"type", "base64"}, {"media_type", "application/pdf"}, {"data", media.base64}}));
  if (media.mediaType.rfind("image/", 0) != 0)
    return Outcome::err(shared::invalidRequest("Anthropic Messages does not support media type " +
                                               part.media.mediaType));
  return Outcome::ok(image(Json{{"type", "base64"}, {"media_type", media.mediaType}, {"data", media.base64}}));
}

// Tool results may carry structured text, images and documents; keep media
// provider-native instead of JSON-stringifying base64 into prompt text.
lazycode::Result<Json, schema::AIError> lowerToolResultContentItem(const lazycode::schema::tool::Content &item,
                                                                  const route::Request &request) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  if (const auto *text = std::get_if<lazycode::schema::tool::TextContent>(&item))
    return Outcome::ok(Json{{"type", "text"}, {"text", text->text}});
  const auto &file = std::get<lazycode::schema::tool::FileContent>(item);
  return lowerMedia(shared::toolFileMedia(file), request, std::nullopt);
}

lazycode::Result<Json, schema::AIError> lowerToolResultContent(const schema::ToolResultPart &part,
                                                               const route::Request &request) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const auto *content = std::get_if<schema::ToolResultContent>(&part.result);
  // Text, JSON and error results stay a string for existing cassettes.
  if (content == nullptr) return Outcome::ok(shared::toolResultText(part));
  Json out = Json::array();
  for (const auto &item : content->value) {
    auto lowered = lowerToolResultContentItem(item, request);
    if (!lowered) return Outcome::err(lowered.error());
    out.push_back(std::move(lowered).value());
  }
  return Outcome::ok(std::move(out));
}

// This route streamed the block with an empty signature, so it takes one
// back; Anthropic only leaves it empty on a block cut off mid-stream.
bool requireThinkingSignature(const route::Request &request, const std::optional<std::string> &signature) {
  const auto &compatibility = request.model.language ? request.model.language->compatibility : std::nullopt;
  if (compatibility && compatibility->requireSignature) return *compatibility->requireSignature;
  if (signature && signature->empty()) return false;
  const std::string provider = lowercased(request.model.provider);
  const std::string modelID = lowercased(request.model.id);
  const std::string baseURL = lowercased(baseURLOf(request));
  if (provider == "kimi-for-coding" || provider == "moonshotai" || provider == "moonshotai-cn" ||
      modelID.rfind("kimi-", 0) == 0 || baseURL.find("api.kimi.com/coding") != std::string::npos ||
      baseURL.find("api.moonshot.ai/anthropic") != std::string::npos ||
      baseURL.find("api.moonshot.cn/anthropic") != std::string::npos)
    return false;
  if (provider.find("xiaomi") != std::string::npos || modelID.find("mimo") != std::string::npos ||
      baseURL.find("xiaomimimo.com") != std::string::npos)
    return false;
  if (modelID.rfind("qwen", 0) == 0 || modelID.rfind("minimax-", 0) == 0) return false;
  return true;
}

// Opus 4.8 and every Claude 5 model accept mid-conversation system messages;
// later versions inherit support.
bool supportsNativeSystemUpdates(const route::Request &request) {
  if (request.model.language && request.model.language->capabilities &&
      request.model.language->capabilities->systemUpdates)
    return *request.model.language->capabilities->systemUpdates;
  const auto version = utils::claude_model::claudeVersion(request.model.id);
  if (!version) return false;
  if (version->family == "opus" && version->major == 4) return version->minor >= 8;
  return version->major >= 5;
}

bool acceptsNativeSystemAfter(const std::optional<Json> &message) {
  if (!message || !message->is_object()) return false;
  const std::string role = message->value("role", std::string());
  if (role == "user") return true;
  if (role != "assistant") return false;
  const Json *content = member(*message, "content");
  if (content == nullptr || !content->is_array() || content->empty()) return false;
  const Json &last = content->back();
  return last.is_object() && last.value("type", std::string()) == "server_tool_use";
}

// Whether an earlier local tool call is still waiting for its result.
bool splitsLocalToolResults(const std::vector<schema::Message> &messages, size_t index) {
  std::set<std::string> pending;
  for (size_t at = 0; at < index; ++at) {
    const auto &message = messages[at];
    if (const auto *assistant = std::get_if<schema::AssistantMessage>(&message)) {
      for (const auto &part : assistant->content)
        if (const auto *call = std::get_if<schema::ToolCallPart>(&part))
          if (call->providerExecuted != true) pending.insert(call->id);
    } else if (const auto *tool = std::get_if<schema::ToolMessage>(&message)) {
      for (const auto &part : tool->content) pending.erase(part.id);
    }
  }
  return !pending.empty();
}


lazycode::Result<Json, schema::AIError> lowerNativeSystemUpdate(const schema::Message &message,
                                                               utils::cache::Breakpoints &breakpoints) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  std::vector<schema::TextPart> parts;
  bool supported = true;
  std::visit(
      [&](const auto &content) {
        for (const auto &part : content.content) {
          if constexpr (requires { std::visit([](const auto &) {}, part); }) {
            std::visit(
                [&](const auto &item) {
                  using Item = std::decay_t<decltype(item)>;
                  if constexpr (std::is_same_v<Item, schema::TextPart>) parts.push_back(item);
                  else supported = false;
                },
                part);
          } else {
            supported = false;
          }
        }
      },
      message);
  if (!supported) return Outcome::err(shared::unsupportedContent("Anthropic Messages", "system", {"text"}));
  Json content = Json::array();
  for (const auto &part : parts) {
    Json block{{"type", "text"}, {"text", part.text}};
    if (auto control = cacheControl(breakpoints, part.cache)) block["cache_control"] = std::move(*control);
    content.push_back(std::move(block));
  }
  return Outcome::ok(Json{{"role", "system"}, {"content", std::move(content)}});
}

lazycode::Result<Json, schema::AIError> lowerWrappedSystemUpdate(const schema::Message &message,
                                                                 utils::cache::Breakpoints &breakpoints) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  auto part = shared::wrappedSystemUpdate("Anthropic Messages", message);
  if (!part) return Outcome::err(part.error());
  Json block{{"type", "text"}, {"text", part.value().text}};
  if (auto control = cacheControl(breakpoints, part.value().cache)) block["cache_control"] = std::move(*control);
  return Outcome::ok(std::move(block));
}

lazycode::Result<Json, schema::AIError> lowerToolsUpdate(const schema::Message &message,
                                                           const schema::ToolChanges &update,
                                                           utils::cache::Breakpoints &breakpoints) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const bool hasContent = std::visit([](const auto &value) { return !value.content.empty(); }, message);
  Json text = Json::array();
  if (hasContent) {
    auto native = lowerNativeSystemUpdate(message, breakpoints);
    if (!native) return Outcome::err(native.error());
    text = std::move(native).value()["content"];
  }
  Json content = Json::array();
  for (const auto &tool : lazycode::ai::flattenTools(update.add))
    content.push_back(Json{{"type", "tool_addition"},
                           {"tool", {{"type", "tool_definition"}, {"definition", lowerTool(breakpoints, tool)}}}});
  for (const auto &name : update.remove)
    content.push_back(Json{{"type", "tool_removal"}, {"tool", {{"type", "tool_reference"}, {"name", name}}}});
  for (auto &item : text) content.push_back(std::move(item));
  return Outcome::ok(Json{{"role", "system"}, {"content", std::move(content)}});
}

void appendToUserTurn(std::vector<Json> &messages, Json block) {
  if (!messages.empty() && messages.back().is_object() && messages.back().value("role", std::string()) == "user") {
    messages.back()["content"].push_back(std::move(block));
    return;
  }
  messages.push_back(Json{{"role", "user"}, {"content", Json::array({std::move(block)})}});
}

lazycode::Result<std::vector<Json>, schema::AIError> lowerMessages(const route::Request &request,
                                                                utils::cache::Breakpoints &breakpoints) {
  using MessagesOutcome = lazycode::Result<std::vector<Json>, schema::AIError>;
  std::vector<Json> messages;
  const bool holdUpdates = supportsNativeSystemUpdates(request);
  std::vector<schema::Message> held;
  const auto releaseHeld = [&]() -> std::optional<schema::AIError> {
    std::optional<Json> last;
    for (auto it = messages.rbegin(); it != messages.rend(); ++it)
      if (it->value("role", std::string()) != "system") {
        last = *it;
        break;
      }
    const bool native = acceptsNativeSystemAfter(last);
    for (const auto &update : held) {
      if (const auto tools = lazycode::ai::toolsUpdate(update)) {
        if (!native)
          return shared::invalidRequest(
              "Anthropic Messages tool updates must follow a user message or tool result");
        auto lowered = lowerToolsUpdate(update, *tools, breakpoints);
        if (!lowered) return lowered.error();
        if (!lowered.value()["content"].empty()) messages.push_back(std::move(lowered).value());
        continue;
      }
      if (native) {
        auto lowered = lowerNativeSystemUpdate(update, breakpoints);
        if (!lowered) return lowered.error();
        messages.push_back(std::move(lowered).value());
      } else {
        auto lowered = lowerWrappedSystemUpdate(update, breakpoints);
        if (!lowered) return lowered.error();
        appendToUserTurn(messages, std::move(lowered).value());
      }
    }
    held.clear();
    return std::nullopt;
  };

  for (size_t index = 0; index < request.messages.size(); ++index) {
    const schema::Message &message = request.messages[index];
    if (std::holds_alternative<schema::SystemMessage>(message)) {
      if (const auto update = lazycode::ai::effort_updates::effortUpdate(message)) {
        // Accepted at any position, so the text-update placement rules do not apply.
        Json effort = Json::object();
        effort["role"] = "system";
        effort["content"] = Json::array();
        effort["output_config"] = Json{{"effort", update->effort.value_or(DEFAULT_EFFORT)}};
        messages.push_back(std::move(effort));
        continue;
      }
      // Held like text updates, so one between a tool call and its result lands after the result.
      if (lazycode::ai::toolsUpdate(message).has_value()) {
        held.push_back(message);
        continue;
      }
      if (splitsLocalToolResults(request.messages, index))
        return MessagesOutcome::err(shared::invalidRequest(
            "Anthropic Messages system updates cannot split a local tool call from its tool result"));
      if (holdUpdates) {
        held.push_back(message);
        continue;
      }
      auto lowered = lowerWrappedSystemUpdate(message, breakpoints);
      if (!lowered) return MessagesOutcome::err(lowered.error());
      appendToUserTurn(messages, std::move(lowered).value());
      continue;
    }

    if (const auto *user = std::get_if<schema::UserMessage>(&message)) {
      Json content = Json::array();
      for (const auto &part : user->content) {
        if (const auto *text = std::get_if<schema::TextPart>(&part)) {
          if (text->text.find_first_not_of(" \t\n\r") == std::string::npos) continue;
          Json block{{"type", "text"}, {"text", text->text}};
          if (auto control = cacheControl(breakpoints, text->cache)) block["cache_control"] = std::move(*control);
          content.push_back(std::move(block));
          continue;
        }
        if (const auto *media = std::get_if<schema::MediaPart>(&part)) {
          auto lowered = lowerMedia(*media, request, &breakpoints);
          if (!lowered) return MessagesOutcome::err(lowered.error());
          content.push_back(std::move(lowered).value());
          continue;
        }
      }
      if (!content.empty()) messages.push_back(Json{{"role", "user"}, {"content", std::move(content)}});
      continue;
    }

    if (const auto *assistant = std::get_if<schema::AssistantMessage>(&message)) {
      Json content = Json::array();
      std::optional<schema::AIError> failure;
      for (const auto &part : assistant->content) {
        if (failure) break;
        if (const auto *compaction = std::get_if<schema::CompactionPart>(&part)) {
          std::visit(
              [&](const auto &item) {
                using T = std::decay_t<decltype(item)>;
                std::optional<std::string> text;
                if constexpr (std::is_same_v<T, schema::SummaryCompactionPart>) text = item.text;
                if (item.provider != request.model.provider || !text) {
                  failure = shared::invalidRequest(
                      "Compaction state must be replayed to its originating provider and API");
                  return;
                }
                content.push_back(Json{{"type", "compaction"}, {"content", *text}});
              },
              *compaction);
          continue;
        }
        if (const auto *text = std::get_if<schema::TextPart>(&part)) {
          if (text->text.find_first_not_of(" \t\n\r") == std::string::npos) continue;
          Json block{{"type", "text"}, {"text", text->text}};
          if (auto control = cacheControl(breakpoints, text->cache)) block["cache_control"] = std::move(*control);
          content.push_back(std::move(block));
          continue;
        }
        if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
          const std::string metadataKey = metadataKeyOf(request);
          std::optional<std::string> signature = reasoning->encrypted;
          if (!signature && reasoning->native) {
            const Json *entry = member(*reasoning->native, metadataKey.c_str());
            if (entry != nullptr) {
              const Json *value = member(*entry, "signature");
              if (value != nullptr && value->is_string()) signature = value->get<std::string>();
            }
          }
          std::optional<std::string> redactedData;
          if (reasoning->native) {
            const Json *entry = member(*reasoning->native, metadataKey.c_str());
            if (entry != nullptr) {
              const Json *value = member(*entry, "redactedData");
              if (value != nullptr && value->is_string()) redactedData = value->get<std::string>();
            }
          }
          // A signature marks visible thinking; only signature-less parts
          // carrying redactedData round-trip as opaque redacted_thinking.
          if (!signature && redactedData) {
            content.push_back(Json{{"type", "redacted_thinking"}, {"data", *redactedData}});
            continue;
          }
          if (!signature || signature->find_first_not_of(" \t\n\r") == std::string::npos) {
            if (reasoning->text.find_first_not_of(" \t\n\r") != std::string::npos &&
                !requireThinkingSignature(request, signature))
              content.push_back(Json{{"type", "thinking"}, {"thinking", reasoning->text}, {"signature", ""}});
            continue;
          }
          content.push_back(
              Json{{"type", "thinking"}, {"thinking", reasoning->text}, {"signature", *signature}});
          continue;
        }
        if (const auto *call = std::get_if<schema::ToolCallPart>(&part)) {
          content.push_back(call->providerExecuted ? lowerServerToolCall(*call)
                                                  : lowerToolCall(*call, breakpoints));
          continue;
        }
        if (const auto *result = std::get_if<schema::ToolResultPart>(&part); result && result->providerExecuted) {
          auto lowered = lowerServerToolResult(*result, metadataKeyOf(request));
          if (!lowered) {
            failure = lowered.error();
            break;
          }
          content.push_back(std::move(lowered).value());
          continue;
        }
        failure = shared::invalidRequest(
            "Anthropic Messages assistant messages only support text, reasoning, and tool-call content for now");
      }
      if (failure) return MessagesOutcome::err(*failure);
      if (content.empty()) continue;
      if (const auto released = releaseHeld()) return MessagesOutcome::err(*released);
      messages.push_back(Json{{"role", "assistant"}, {"content", std::move(content)}});
      continue;
    }

    const auto *tool = std::get_if<schema::ToolMessage>(&message);
    if (tool == nullptr) continue;
    Json content = Json::array();
    for (const auto &part : tool->content) {
      auto lowered = lowerToolResultContent(part, request);
      if (!lowered) return MessagesOutcome::err(lowered.error());
      Json block{{"type", "tool_result"}, {"tool_use_id", scrubToolCallID(part.id)},
                 {"content", std::move(lowered).value()}};
      if (std::holds_alternative<schema::ToolResultError>(part.result)) block["is_error"] = true;
      if (auto control = cacheControl(breakpoints, part.cache)) block["cache_control"] = std::move(*control);
      content.push_back(std::move(block));
    }
    const bool previousToolResults =
        !messages.empty() && messages.back().value("role", std::string()) == "user" &&
        std::all_of(messages.back()["content"].begin(), messages.back()["content"].end(),
                    [](const Json &block) { return block.value("type", std::string()) == "tool_result"; });
    if (previousToolResults) {
      for (auto &block : content) messages.back()["content"].push_back(std::move(block));
    } else {
      messages.push_back(Json{{"role", "user"}, {"content", std::move(content)}});
    }
  }
  if (const auto released = releaseHeld()) return MessagesOutcome::err(*released);
  return MessagesOutcome::ok(std::move(messages));
}

}  // namespace

namespace {

constexpr int ANTHROPIC_BREAKPOINT_CAP = 4;

// --- thinking ---------------------------------------------------------------

bool isThinkingOff(const std::optional<Thinking> &thinking) {
  return thinking && (thinking->type == "disabled" || thinking->type == "between_tools");
}



Thinking decodeThinking(const Json &input) {
  lazycode::schema::ObjectDecoder fields(input);
  const std::string type = fields.required<std::string>("type");
  Thinking out{.type = type};
  if (type == "enabled" || type == "adaptive") {
    out.display = fields.optional<std::string>("display");
    if (fields.has("block_binding")) {
      lazycode::schema::ObjectDecoder binding(fields.required<Json>("block_binding"));
      ThinkingBlockBinding decoded;
      decoded.prefixMismatchBehavior = binding.optional<std::string>("prefix_mismatch_behavior");
      out.blockBinding = std::move(decoded);
    }
  }
  if (type == "enabled") {
    if (fields.has("budgetTokens")) out.budgetTokens = fields.required<double>("budgetTokens");
    else if (fields.has("budget_tokens")) out.budgetTokens = fields.required<double>("budget_tokens");
    else fields.fail("budgetTokens", "missing required property");
  } else if (type != "adaptive" && type != "disabled" && type != "between_tools") {
    fields.fail("type", "expected enabled, adaptive, disabled or between_tools");
  }
  return out;
}

Json thinkingJson(const Thinking &thinking) {
  Json out{{"type", thinking.type}};
  if (thinking.budgetTokens) out["budget_tokens"] = *thinking.budgetTokens;
  if (thinking.display) out["display"] = *thinking.display;
  if (thinking.blockBinding) {
    Json binding = Json::object();
    if (thinking.blockBinding->prefixMismatchBehavior)
      binding["prefix_mismatch_behavior"] = *thinking.blockBinding->prefixMismatchBehavior;
    out["block_binding"] = std::move(binding);
  }
  return out;
}

bool supportsThinkingBinding(const route::Request &request) {
  struct Facts {
    std::optional<schema::Capabilities> capabilities;
    std::string id;
  } facts;
  if (request.model.language) facts.capabilities = request.model.language->capabilities;
  facts.id = request.model.id;
  return utils::claude_model::supportsThinkingBlockBinding(facts);
}

std::optional<Thinking> applyThinkingBindingDefault(const route::Request &request,
                                                   std::optional<Thinking> thinking) {
  if (isThinkingOff(thinking)) return thinking;
  if (!supportsThinkingBinding(request)) return thinking;
  Thinking out = thinking.value_or(Thinking{.type = "adaptive"});
  ThinkingBlockBinding binding;
  binding.prefixMismatchBehavior = "drop_block";
  if (out.blockBinding && out.blockBinding->prefixMismatchBehavior)
    binding.prefixMismatchBehavior = out.blockBinding->prefixMismatchBehavior;
  out.blockBinding = std::move(binding);
  return out;
}

// Anthropic requires an explicit thinking budget below max_tokens and at or
// above its minimum.
std::optional<Thinking> fitThinking(std::optional<Thinking> thinking, double maxTokens) {
  if (thinking && thinking->type == "enabled")
    thinking->budgetTokens =
        shared::fitThinkingBudget(thinking->budgetTokens.value_or(0), maxTokens, MIN_THINKING_BUDGET);
  return thinking;
}

// --- options ----------------------------------------------------------------

ContextManagement decodeContextManagement(const Json &input) {
  lazycode::schema::ObjectDecoder fields(input);
  const Json edits = fields.required<Json>("edits");
  if (!edits.is_array()) fields.fail("edits", "expected an array");
  ContextManagement out;
  for (const auto &editJson : edits) {
    lazycode::schema::ObjectDecoder edit(editJson);
    ContextEdit next;
    next.type = edit.required<std::string>("type");
    if (next.type != "compact_20260112") edit.fail("type", "expected compact_20260112");
    if (edit.has("trigger")) {
      const Json triggerJson = edit.required<Json>("trigger");
      lazycode::schema::ObjectDecoder trigger(triggerJson);
      if (trigger.required<std::string>("type") != "input_tokens") trigger.fail("type", "expected input_tokens");
      if (trigger.required<double>("value") < 50000) trigger.fail("value", "must be at least 50000");
      next.trigger = trigger.value();
    }
    next.pauseAfterCompaction = edit.optional<bool>("pauseAfterCompaction");
    next.instructions = edit.optional<std::string>("instructions");
    out.edits.push_back(std::move(next));
  }
  return out;
}

void decodeCacheControl(const Json &input) {
  lazycode::schema::ObjectDecoder fields(input);
  if (fields.required<std::string>("type") != "ephemeral") fields.fail("type", "expected ephemeral");
  if (fields.has("ttl")) {
    const std::string ttl = fields.required<std::string>("ttl");
    if (!schema::isValidCacheTTL(ttl)) fields.fail("ttl", "expected a duration such as 5m or 1h");
  }
}

Json decodeMetadata(const Json &input) {
  lazycode::schema::ObjectDecoder fields(input);
  Json out = Json::object();
  if (!fields.has("user_id")) return out;
  const Json &value = fields.value()["user_id"];
  if (value.is_null()) {
    out["user_id"] = nullptr;
    return out;
  }
  out["user_id"] = fields.required<std::string>("user_id");
  return out;
}

Json decodeContainer(const Json &input) {
  if (input.is_string()) return input;
  lazycode::schema::ObjectDecoder fields(input);
  Json out = Json::object();
  for (const char *key : {"id", "skills"}) {
    if (!fields.has(key)) continue;
    const Json &value = fields.value()[key];
    if (value.is_null()) {
      out[key] = nullptr;
      continue;
    }
    if (std::string(key) == "id") out[key] = fields.required<std::string>(key);
    else out[key] = fields.required<Json>(key);
  }
  return out;
}

OutputConfig decodeOutputConfig(const Json &input) {
  lazycode::schema::ObjectDecoder fields(input);
  OutputConfig out;
  if (fields.has("effort")) {
    const Json &value = fields.value()["effort"];
    if (!value.is_null()) out.effort = fields.required<std::string>("effort");
  }
  if (fields.has("format")) {
    const Json &value = fields.value()["format"];
    if (!value.is_null()) {
      const Json formatJson = fields.required<Json>("format");
      lazycode::schema::ObjectDecoder format(formatJson);
      if (format.required<std::string>("type") != "json_schema") format.fail("type", "expected json_schema");
      const Json jsonSchema = format.required<Json>("schema");
      if (!jsonSchema.is_object()) format.fail("schema", "expected an object");
      out.format = format.value();
    }
  }
  return out;
}

}  // namespace

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input) {
  using Outcome = lazycode::Result<Options, schema::AIError>;
  if (!input.is_object())
    return Outcome::err(shared::invalidRequest("Anthropic Messages options must be an object"));
  try {
    lazycode::schema::ObjectDecoder fields(input);
    Options out;
    if (fields.has("contextManagement"))
      out.contextManagement = decodeContextManagement(fields.required<Json>("contextManagement"));
    if (fields.has("thinking")) out.thinking = decodeThinking(fields.required<Json>("thinking"));
    out.effort = fields.optional<std::string>("effort");
    if (fields.has("service_tier")) out.serviceTier = fields.required<std::string>("service_tier");
    else if (fields.has("serviceTier")) out.serviceTier = fields.required<std::string>("serviceTier");
    out.speed = fields.optional<std::string>("speed");
    if (fields.has("metadata")) out.metadata = decodeMetadata(fields.required<Json>("metadata"));
    if (fields.has("container")) out.container = decodeContainer(fields.required<Json>("container"));
    if (fields.has("inference_geo")) {
      const Json &value = fields.value()["inference_geo"];
      if (!value.is_null()) out.inferenceGeo = fields.required<std::string>("inference_geo");
    } else if (fields.has("inferenceGeo")) {
      const Json &value = fields.value()["inferenceGeo"];
      if (!value.is_null()) out.inferenceGeo = fields.required<std::string>("inferenceGeo");
    }
    if (fields.has("cache_control")) {
      decodeCacheControl(fields.required<Json>("cache_control"));
      out.cacheControl = utils::cache::CacheControl{.type = "ephemeral"};
      if (fields.value()["cache_control"].contains("ttl"))
        out.cacheControl->ttl = fields.value()["cache_control"]["ttl"].get<std::string>();
    } else if (fields.has("cacheControl")) {
      decodeCacheControl(fields.required<Json>("cacheControl"));
      out.cacheControl = utils::cache::CacheControl{.type = "ephemeral"};
      if (fields.value()["cacheControl"].contains("ttl"))
        out.cacheControl->ttl = fields.value()["cacheControl"]["ttl"].get<std::string>();
    }
    if (fields.has("output_config")) out.outputConfig = decodeOutputConfig(fields.required<Json>("output_config"));
    else if (fields.has("outputConfig")) out.outputConfig = decodeOutputConfig(fields.required<Json>("outputConfig"));
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  auto decoded = decodeOptions(request.native.value_or(Json::object()));
  if (!decoded) co_return Outcome::err(decoded.error());
  const Options &options = decoded.value();
  const auto management = options.contextManagement;
  const auto outputConfig = options.outputConfig;
  const std::optional<Json> format = outputConfig ? outputConfig->format : std::nullopt;
  const std::optional<std::string> requestedEffort =
      options.effort ? options.effort : (outputConfig ? outputConfig->effort : std::nullopt);
  const auto updates = lazycode::ai::effort_updates::resolveEffortUpdates(request, requestedEffort);

  // Allocate the 4-breakpoint budget in invalidation order: tools, system,
  // messages. Tools live highest in the cache hierarchy, so over-marked
  // requests keep their tool hints and shed the message-tail ones first.
  utils::cache::Breakpoints breakpoints = utils::cache::newBreakpoints(ANTHROPIC_BREAKPOINT_CAP);
  const auto definitions = lazycode::ai::flattenTools(updates.request.tools);
  std::optional<Json> tools;
  if (!definitions.empty()) {
    tools = Json::array();
    for (const auto &tool : definitions) tools->push_back(lowerTool(breakpoints, tool));
  }
  // Anthropic rejects tool_choice when no tool is declared; "none" is only
  // meaningful with tools present.
  const bool declared = tools.has_value() || lazycode::ai::addsTools(request);
  std::optional<Json> toolChoice;
  if (declared && request.toolChoice) toolChoice = lowerToolChoice(*request.toolChoice);

  std::optional<Json> system;
  {
    Json parts = Json::array();
    for (const auto &part : request.system) {
      if (part.text.empty()) continue;
      Json block{{"type", "text"}, {"text", part.text}};
      if (auto control = cacheControl(breakpoints, part.cache)) block["cache_control"] = std::move(*control);
      parts.push_back(std::move(block));
    }
    if (!parts.empty()) system = std::move(parts);
  }

  auto messages = lowerMessages(updates.request, breakpoints);
  if (!messages) co_return Outcome::err(messages.error());
  utils::cache::warnDropped(breakpoints, "Anthropic Messages", ANTHROPIC_BREAKPOINT_CAP);

  const double maxTokens = request.maxTokens.value_or(DEFAULT_MAX_TOKENS);
  Json body{
      {"model", request.model.id},
      {"messages", std::move(messages).value()},
      {"stream", true},
      {"max_tokens", maxTokens},
  };
  if (system) body["system"] = std::move(*system);
  if (tools) body["tools"] = std::move(*tools);
  if (toolChoice) body["tool_choice"] = std::move(*toolChoice);
  if (request.temperature) body["temperature"] = *request.temperature;
  if (request.topP) body["top_p"] = *request.topP;
  if (request.topK) body["top_k"] = *request.topK;
  if (request.stop) body["stop_sequences"] = *request.stop;
  if (const auto thinking = applyThinkingBindingDefault(request, fitThinking(options.thinking, maxTokens)))
    body["thinking"] = thinkingJson(*thinking);
  if (updates.effort || format) {
    Json output_config = Json::object();
    if (updates.effort) output_config["effort"] = *updates.effort;
    if (format) output_config["format"] = *format;
    body["output_config"] = std::move(output_config);
  }
  if (options.cacheControl) {
    Json control{{"type", options.cacheControl->type}};
    if (options.cacheControl->ttl) control["ttl"] = *options.cacheControl->ttl;
    body["cache_control"] = std::move(control);
  }
  if (options.container) body["container"] = *options.container;
  if (options.inferenceGeo) body["inference_geo"] = *options.inferenceGeo;
  if (options.metadata) body["metadata"] = *options.metadata;
  if (options.serviceTier) body["service_tier"] = *options.serviceTier;
  if (options.speed) body["speed"] = *options.speed;
  if (management) {
    Json edits = Json::array();
    for (const auto &edit : management->edits) {
      Json item{{"type", edit.type}};
      if (edit.trigger) item["trigger"] = *edit.trigger;
      if (edit.pauseAfterCompaction) item["pause_after_compaction"] = *edit.pauseAfterCompaction;
      if (edit.instructions) item["instructions"] = *edit.instructions;
      edits.push_back(std::move(item));
    }
    body["context_management"] = Json{{"edits", std::move(edits)}};
  }
  co_return Outcome::ok(std::move(body));
}

}  // namespace lazycode::ai::protocols::anthropic_messages
