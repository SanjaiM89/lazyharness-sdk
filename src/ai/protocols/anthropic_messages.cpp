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
#include "ai/provider_error.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/protocols/utils/claude_model.hpp"
#include "ai/protocols/utils/lifecycle.hpp"
#include "ai/protocols/utils/tool_stream.hpp"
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
      const Json citationsValue = fields.required<Json>("citations");
      lazycode::schema::ObjectDecoder citations(citationsValue);
      citations.required<bool>("enabled");
      out.citations = citations.value();
    }
    if (fields.has("transformations")) {
      const Json transformationsValue = fields.required<Json>("transformations");
      lazycode::schema::ObjectDecoder transformations(transformationsValue);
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
                if (item.provider != request.model.provider) {
                  failure = shared::invalidRequest(
                      "Compaction state must be replayed to its originating provider and API");
                  return;
                }
                content.push_back(Json{{"type", "compaction"},
                                       {"content", text ? Json(*text) : Json(nullptr)}});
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
      const Json bindingValue = fields.required<Json>("block_binding");
      lazycode::schema::ObjectDecoder binding(bindingValue);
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

// --- the stream -------------------------------------------------------------

namespace lifecycle = utils::lifecycle;
namespace tool_stream = utils::tool_stream;

namespace {

constexpr const char *ADAPTER = "anthropic-messages";

const std::set<std::string> SSE_EVENTS = {
    "message",        "message_start",       "message_delta", "message_stop",
    "content_block_start", "content_block_delta", "content_block_stop", "ping", "error"};

const std::set<std::string> STREAM_BLOCK_TYPES = {
    "compaction", "text", "thinking", "redacted_thinking", "tool_use", "server_tool_use"};

const std::set<std::string> STREAM_DELTA_TYPES = {
    "compaction_delta", "text_delta", "thinking_delta", "signature_delta", "input_json_delta"};

const std::map<std::string, std::string> SERVER_TOOL_RESULT_NAMES = {
    {"web_search_tool_result", "web_search"},
    {"code_execution_tool_result", "code_execution"},
    {"web_fetch_tool_result", "web_fetch"}};

std::optional<std::string> streamStringAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_string()) return std::nullopt;
  return value->get<std::string>();
}

std::optional<double> streamNumberAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_number()) return std::nullopt;
  return value->get<double>();
}

// JavaScript's `${number}` for the integer indexes these protocols use.
std::string indexString(double index) { return std::to_string(static_cast<long long>(index)); }

Json nativeMetadata(const std::string &key, Json metadata) { return Json{{key, std::move(metadata)}}; }

bool validUsage(const Json &usage) {
  if (!usage.is_object()) return false;
  const auto optionalNumber = [&](const char *key) {
    const Json *value = member(usage, key);
    return value == nullptr || value->is_null() || value->is_number();
  };
  for (const char *key : {"input_tokens", "output_tokens", "cache_creation_input_tokens",
                          "cache_read_input_tokens"})
    if (!optionalNumber(key)) return false;
  if (const Json *server = member(usage, "server_tool_use"); server != nullptr && !server->is_null()) {
    if (!server->is_object()) return false;
    if (const Json *searches = member(*server, "web_search_requests");
        searches != nullptr && !searches->is_null() && !searches->is_number())
      return false;
  }
  if (const Json *details = member(usage, "output_tokens_details"); details != nullptr && !details->is_null()) {
    if (!details->is_object()) return false;
    if (const Json *thinking = member(*details, "thinking_tokens");
        thinking != nullptr && !thinking->is_null() && !thinking->is_number())
      return false;
  }
  if (const Json *iterations = member(usage, "iterations")) {
    if (!iterations->is_array()) return false;
    for (const auto &item : *iterations)
      if (!validUsage(item)) return false;
  }
  return true;
}

bool validBlock(const Json &block) {
  if (!block.is_object()) return false;
  const Json *type = member(block, "type");
  if (type == nullptr || !type->is_string()) return false;
  for (const char *key : {"id", "name", "text", "thinking", "signature", "data", "tool_use_id"})
    if (const Json *value = member(block, key); value != nullptr && !value->is_string()) return false;
  return true;
}

bool validDelta(const Json &delta) {
  if (!delta.is_object()) return false;
  const auto optionalString = [&](const char *key, bool nullable) {
    const Json *value = member(delta, key);
    if (value == nullptr || value->is_string()) return true;
    return nullable && value->is_null();
  };
  if (!optionalString("content", true)) return false;
  for (const char *key : {"type", "text", "thinking", "partial_json", "signature"})
    if (!optionalString(key, false)) return false;
  if (!optionalString("stop_reason", true) || !optionalString("stop_sequence", true)) return false;
  if (const Json *stop = member(delta, "stop_details"); stop != nullptr && !stop->is_null()) {
    if (!stop->is_object()) return false;
    for (const char *key : {"category", "explanation"})
      if (const Json *value = member(*stop, key); value != nullptr && !value->is_null() && !value->is_string())
        return false;
  }
  return true;
}

bool isServerToolResultType(const std::string &type) {
  return SERVER_TOOL_RESULT_NAMES.count(type) != 0;
}

// Server tool result blocks arrive whole in content_block_start; the payload
// round-trips as native replay state.
std::optional<schema::StreamEvent> serverToolResultEvent(const Json &block, const std::string &metadataKey) {
  const auto type = streamStringAt(block, "type");
  if (!type || !isServerToolResultType(*type)) return std::nullopt;
  const Json *content = member(block, "content");
  std::string errorPayload;
  if (content != nullptr && content->is_object()) {
    const Json *contentType = member(*content, "type");
    if (contentType != nullptr && contentType->is_string()) errorPayload = contentType->get<std::string>();
  }
  static constexpr std::string_view TOOL_RESULT_ERROR = "_tool_result_error";
  const bool isError = errorPayload.size() >= TOOL_RESULT_ERROR.size() &&
                       errorPayload.compare(errorPayload.size() - TOOL_RESULT_ERROR.size(),
                                            TOOL_RESULT_ERROR.size(), TOOL_RESULT_ERROR) == 0;
  schema::ToolResult result;
  result.id = streamStringAt(block, "tool_use_id").value_or("");
  result.name = SERVER_TOOL_RESULT_NAMES.at(*type);
  result.result = isError ? schema::ToolResultValue(schema::ToolResultError{content != nullptr ? *content : Json()})
                          : schema::ToolResultValue(schema::ToolResultJson{content != nullptr ? *content : Json()});
  result.providerExecuted = true;
  result.native = nativeMetadata(metadataKey, Json{{"blockType", *type}, {"result", content != nullptr ? *content : Json()}});
  return schema::stream_event::toolResult(std::move(result));
}

// --- parser state -----------------------------------------------------------

struct SignatureState {
  std::string signature;
  bool streamed = false;

  bool operator==(const SignatureState &) const = default;
};

struct PendingFinish {
  schema::FinishDetails details;
  std::optional<schema::NativeMetadata> native;

  bool operator==(const PendingFinish &) const = default;
};

struct StreamParserState {
  std::string provider;
  // A compaction block's summary so far; null means the provider failed to
  // produce one.
  std::map<double, std::optional<std::string>> compactions;
  std::string metadataKey;
  tool_stream::State<double> tools;
  // `streamed` once a signature_delta arrived: the first replaces the
  // content_block_start signature, later ones append.
  std::map<double, SignatureState> reasoningSignatures;
  std::optional<schema::Usage> usage;
  std::optional<PendingFinish> pendingFinish;
  lifecycle::State lifecycle;
};

Json encodeStreamLifecycle(const lifecycle::State &state) {
  Json text = Json::array();
  for (const auto &id : state.text) text.push_back(id);
  Json reasoning = Json::array();
  for (const auto &id : state.reasoning) reasoning.push_back(id);
  return Json{{"started", state.started},
              {"text", std::move(text)},
              {"reasoning", std::move(reasoning)},
              {"refused", state.refused}};
}

lifecycle::State decodeStreamLifecycle(const Json &input) {
  lifecycle::State state;
  if (!input.is_object()) return state;
  state.started = input.value("started", false);
  state.refused = input.value("refused", false);
  if (const Json *text = member(input, "text"); text != nullptr && text->is_array())
    for (const auto &id : *text)
      if (id.is_string()) state.text.insert(id.get<std::string>());
  if (const Json *reasoning = member(input, "reasoning"); reasoning != nullptr && reasoning->is_array())
    for (const auto &id : *reasoning)
      if (id.is_string()) state.reasoning.insert(id.get<std::string>());
  return state;
}

Json encodeStreamTool(const tool_stream::PendingTool &tool) {
  Json out{{"id", tool.id}, {"name", tool.name}, {"input", tool.input}};
  if (tool.nameSpace) out["nameSpace"] = *tool.nameSpace;
  if (tool.providerExecuted) out["providerExecuted"] = *tool.providerExecuted;
  if (tool.native) out["native"] = *tool.native;
  return out;
}

tool_stream::PendingTool decodeStreamTool(const Json &input) {
  tool_stream::PendingTool tool;
  if (!input.is_object()) return tool;
  tool.id = input.value("id", std::string());
  tool.name = input.value("name", std::string());
  tool.input = input.value("input", std::string());
  if (const Json *nameSpace = member(input, "nameSpace"); nameSpace != nullptr && nameSpace->is_string())
    tool.nameSpace = nameSpace->get<std::string>();
  if (const Json *providerExecuted = member(input, "providerExecuted");
      providerExecuted != nullptr && providerExecuted->is_boolean())
    tool.providerExecuted = providerExecuted->get<bool>();
  if (const Json *native = member(input, "native"); native != nullptr && !native->is_null())
    tool.native = *native;
  return tool;
}

Json encodeStreamState(const StreamParserState &state) {
  Json compactions = Json::object();
  for (const auto &[index, content] : state.compactions)
    compactions[std::to_string(index)] = content ? Json(*content) : Json();
  Json signatures = Json::object();
  for (const auto &[index, value] : state.reasoningSignatures)
    signatures[std::to_string(index)] = Json{{"signature", value.signature}, {"streamed", value.streamed}};
  Json tools = Json::object();
  for (const auto &[index, tool] : state.tools) tools[std::to_string(index)] = encodeStreamTool(tool);
  Json out{
      {"provider", state.provider},
      {"compactions", std::move(compactions)},
      {"metadataKey", state.metadataKey},
      {"tools", std::move(tools)},
      {"reasoningSignatures", std::move(signatures)},
      {"lifecycle", encodeStreamLifecycle(state.lifecycle)},
  };
  if (state.usage) out["usage"] = lazycode::schema::encode(*state.usage);
  if (state.pendingFinish) {
    Json pending = lazycode::schema::encode(state.pendingFinish->details);
    if (state.pendingFinish->native) pending["native"] = *state.pendingFinish->native;
    out["pendingFinish"] = std::move(pending);
  }
  return out;
}

StreamParserState decodeStreamState(const Json &input) {
  StreamParserState state;
  if (!input.is_object()) return state;
  state.provider = input.value("provider", std::string());
  state.metadataKey = input.value("metadataKey", std::string());
  if (const Json *compactions = member(input, "compactions"); compactions != nullptr && compactions->is_object())
    for (const auto &[key, value] : compactions->items())
      state.compactions[std::stod(key)] =
          value.is_string() ? std::optional<std::string>(value.get<std::string>()) : std::nullopt;
  if (const Json *tools = member(input, "tools"); tools != nullptr && tools->is_object())
    for (const auto &[key, value] : tools->items()) state.tools[std::stod(key)] = decodeStreamTool(value);
  if (const Json *signatures = member(input, "reasoningSignatures");
      signatures != nullptr && signatures->is_object())
    for (const auto &[key, value] : signatures->items())
      state.reasoningSignatures[std::stod(key)] =
          SignatureState{value.value("signature", std::string()), value.value("streamed", false)};
  if (const Json *lifecycleState = member(input, "lifecycle"))
    state.lifecycle = decodeStreamLifecycle(*lifecycleState);
  if (const Json *usage = member(input, "usage"); usage != nullptr && !usage->is_null())
    state.usage = lazycode::schema::decodeSync<schema::Usage>(*usage);
  if (const Json *pending = member(input, "pendingFinish"); pending != nullptr && !pending->is_null()) {
    PendingFinish finish;
    finish.details = lazycode::schema::decodeSync<schema::FinishDetails>(*pending);
    if (const Json *native = member(*pending, "native"); native != nullptr && !native->is_null())
      finish.native = *native;
    state.pendingFinish = std::move(finish);
  }
  return state;
}

// --- usage ------------------------------------------------------------------

std::optional<schema::Usage> mapStreamUsage(const Json *usage, const std::string &metadataKey,
                                            const Json *frame = nullptr) {
  if (usage == nullptr || !usage->is_object()) return std::nullopt;
  std::vector<Json> iterations;
  const Json *listed = member(*usage, "iterations");
  if (listed != nullptr && listed->is_array() && !listed->empty()) {
    for (const auto &item : *listed) iterations.push_back(item);
  } else {
    iterations.push_back(*usage);
  }
  const Json *last = nullptr;
  if (listed != nullptr && listed->is_array() && !listed->empty()) last = &listed->back();
  const auto sum = [&iterations](const std::function<std::optional<double>(const Json &)> &getter) {
    std::vector<std::optional<double>> values;
    values.reserve(iterations.size());
    for (const auto &item : iterations) values.push_back(getter(item));
    return shared::sumTokens(values);
  };
  const auto count = [](const Json &item, const char *key) { return streamNumberAt(item, key); };

  const auto nonCached = sum([&](const Json &item) { return count(item, "input_tokens"); });
  const auto cacheRead = sum([&](const Json &item) { return count(item, "cache_read_input_tokens"); });
  const auto cacheWrite = sum([&](const Json &item) { return count(item, "cache_creation_input_tokens"); });
  const auto inputTokens = shared::sumTokens({nonCached, cacheRead, cacheWrite});
  const auto outputTokens = sum([&](const Json &item) { return count(item, "output_tokens"); });

  schema::Usage out;
  out.inputTokens = inputTokens;
  out.outputTokens = outputTokens;
  if (last != nullptr) {
    const std::string type = last->value("type", std::string());
    if (type == "message" || type == "fallback_message")
      out.contextTokens = shared::sumTokens({count(*last, "input_tokens"), count(*last, "cache_read_input_tokens"),
                                             count(*last, "cache_creation_input_tokens")});
  }
  out.nonCachedInputTokens = nonCached;
  out.cacheReadInputTokens = cacheRead;
  out.cacheWriteInputTokens = cacheWrite;
  out.reasoningTokens = sum([&](const Json &item) {
    const Json *details = member(item, "output_tokens_details");
    return details != nullptr && details->is_object() ? streamNumberAt(*details, "thinking_tokens")
                                                      : std::nullopt;
  });
  out.totalTokens = shared::totalTokens(inputTokens, outputTokens, std::nullopt);
  if (frame != nullptr)
    if (const auto billing = shared::reportedBilling(*usage, {*frame})) out.cost = billing;
  out.native = Json{{metadataKey, *usage}};
  return out;
}

// Anthropic emits usage on message_start and again on message_delta; the
// final delta carries the authoritative totals. Right-biased merge, with the
// inclusive input total recomputed from the merged breakdown.
std::optional<schema::Usage> mergeStreamUsage(const std::optional<schema::Usage> &left,
                                              const std::optional<schema::Usage> &right,
                                              const std::string &metadataKey) {
  if (!left) return right;
  if (!right) return left;
  const auto pick = [](const std::optional<double> &rightValue, const std::optional<double> &leftValue) {
    return rightValue ? rightValue : leftValue;
  };
  const auto nonCached = pick(right->nonCachedInputTokens, left->nonCachedInputTokens);
  const auto cacheRead = pick(right->cacheReadInputTokens, left->cacheReadInputTokens);
  const auto cacheWrite = pick(right->cacheWriteInputTokens, left->cacheWriteInputTokens);
  const auto inputTokens = shared::sumTokens({nonCached, cacheRead, cacheWrite});
  const auto outputTokens = pick(right->outputTokens, left->outputTokens);
  const auto reasoning = pick(right->reasoningTokens, left->reasoningTokens);
  schema::Usage out;
  out.inputTokens = inputTokens;
  out.outputTokens = outputTokens;
  out.contextTokens = pick(right->contextTokens, left->contextTokens);
  out.nonCachedInputTokens = nonCached;
  out.cacheReadInputTokens = cacheRead;
  out.cacheWriteInputTokens = cacheWrite;
  out.reasoningTokens = reasoning;
  out.totalTokens = shared::totalTokens(inputTokens, outputTokens, std::nullopt);
  out.cost = right->cost ? right->cost : left->cost;
  const auto leftNative = left->native ? member(*left->native, metadataKey.c_str()) : nullptr;
  const auto rightNative = right->native ? member(*right->native, metadataKey.c_str()) : nullptr;
  const auto merged = lazycode::ai::schema::mergeJsonRecords(
      {leftNative != nullptr ? std::optional<Json>(*leftNative) : std::nullopt,
       rightNative != nullptr ? std::optional<Json>(*rightNative) : std::nullopt});
  out.native = Json{{metadataKey, merged.value_or(Json::object())}};
  return out;
}

schema::FinishReason mapStreamFinishReason(const std::string &reason) {
  if (reason == "end_turn" || reason == "stop_sequence" || reason == "pause_turn")
    return schema::FinishReason::stop;
  if (reason == "max_tokens" || reason == "model_context_window_exceeded")
    return schema::FinishReason::length;
  if (reason == "tool_use") return schema::FinishReason::tool_calls;
  if (reason == "refusal") return schema::FinishReason::content_filter;
  if (reason == "schema_enforcement_failed") return schema::FinishReason::error;
  return schema::FinishReason::unknown;
}

schema::AIError invalidStreamEvent(const Json &event) {
  return shared::eventError(ADAPTER, "Invalid anthropic/messages stream event",
                            lazycode::ai::utils::json::encodeJson(event));
}

std::string providerErrorMessage(const Json &event) {
  std::optional<std::string> type;
  std::optional<std::string> message;
  if (const Json *error = member(event, "error"); error != nullptr && error->is_object()) {
    if (const Json *value = member(*error, "type"); value != nullptr && value->is_string())
      type = value->get<std::string>();
    if (const Json *value = member(*error, "message"); value != nullptr && value->is_string())
      message = value->get<std::string>();
  }
  const bool hasType = type && !type->empty();
  const bool hasMessage = message && !message->empty();
  if (hasType && hasMessage) return *type + ": " + *message;
  if (hasMessage) return *message;
  if (hasType) return *type;
  return "Anthropic Messages stream error";
}

}  // namespace
namespace {

using StepResult = std::pair<StreamParserState, std::vector<schema::StreamEvent>>;

StepResult onMessageStart(StreamParserState state, const Json &event) {
  const Json *message = member(event, "message");
  const Json *usage = message != nullptr ? member(*message, "usage") : nullptr;
  if (auto mapped = mapStreamUsage(usage, state.metadataKey))
    state.usage = mergeStreamUsage(state.usage, mapped, state.metadataKey);
  return {std::move(state), {}};
}

StepResult onContentBlockStart(StreamParserState state, const Json &event) {
  const Json &block = event.at("content_block");
  const std::string type = block.value("type", std::string());
  std::vector<schema::StreamEvent> events;

  if (type == "tool_use" || type == "server_tool_use") {
    const auto index = streamNumberAt(event, "index");
    const auto id = streamStringAt(block, "id");
    if (!index || !id) return {std::move(state), {}};
    StreamParserState next = state;
    next.lifecycle = lifecycle::start(state.lifecycle);
    tool_stream::PendingTool tool;
    tool.id = *id;
    tool.name = streamStringAt(block, "name").value_or("");
    if (const Json *input = member(block, "input"); input != nullptr && (!input->is_object() || !input->empty()))
      tool.input = lazycode::ai::utils::json::encodeJson(*input);
    if (type == "server_tool_use") tool.providerExecuted = true;
    next.tools = tool_stream::start(state.tools, *index, std::move(tool));
    schema::ToolInputStart start;
    start.id = *id;
    start.name = block.value("name", std::string());
    if (type == "server_tool_use") start.providerExecuted = true;
    events.push_back(schema::stream_event::toolInputStart(std::move(start)));
    return {std::move(next), std::move(events)};
  }

  if (type == "text" && block.contains("text") && block["text"].is_string()) {
    const std::string id = "text-" + indexString(streamNumberAt(event, "index").value_or(0));
    StreamParserState next = state;
    next.lifecycle = lifecycle::textStart(state.lifecycle, events, id);
    const std::string text = block["text"].get<std::string>();
    if (!text.empty()) next.lifecycle = lifecycle::textDelta(next.lifecycle, events, id, text);
    return {std::move(next), std::move(events)};
  }

  if (type == "thinking" && block.contains("thinking") && block["thinking"].is_string()) {
    const std::string id = "reasoning-" + indexString(streamNumberAt(event, "index").value_or(0));
    const auto signature = streamStringAt(block, "signature");
    std::optional<schema::NativeMetadata> metadata;
    if (signature) metadata = nativeMetadata(state.metadataKey, Json{{"signature", *signature}});
    StreamParserState next = state;
    next.lifecycle = lifecycle::reasoningStart(state.lifecycle, events, id, metadata);
    const std::string thinking = block["thinking"].get<std::string>();
    if (!thinking.empty())
      next.lifecycle = lifecycle::reasoningDelta(next.lifecycle, events, id, thinking, metadata);
    const auto index = streamNumberAt(event, "index");
    if (index && signature) next.reasoningSignatures[*index] = SignatureState{*signature, false};
    return {std::move(next), std::move(events)};
  }

  // Redacted thinking surfaces as an empty reasoning part carrying the
  // opaque payload as `redactedData` metadata; content_block_stop closes it.
  if (type == "redacted_thinking" && block.contains("data") && block["data"].is_string()) {
    StreamParserState next = state;
    next.lifecycle = lifecycle::reasoningStart(
        state.lifecycle, events,
        "reasoning-" + indexString(streamNumberAt(event, "index").value_or(0)),
        nativeMetadata(state.metadataKey, Json{{"redactedData", block["data"]}}));
    return {std::move(next), std::move(events)};
  }

  if (auto result = serverToolResultEvent(block, state.metadataKey)) {
    StreamParserState next = state;
    next.lifecycle = lifecycle::start(state.lifecycle);
    events.push_back(std::move(*result));
    return {std::move(next), std::move(events)};
  }
  return {std::move(state), {}};
}

lazycode::Result<StepResult, schema::AIError> onContentBlockDelta(StreamParserState state,
                                                                  const Json &event) {
  using Outcome = lazycode::Result<StepResult, schema::AIError>;
  const Json &delta = event.at("delta");
  const auto type = streamStringAt(delta, "type");

  if (type && *type == "compaction_delta") {
    const auto index = streamNumberAt(event, "index");
    if (!index || state.compactions.count(*index) == 0 || !delta.contains("content"))
      return Outcome::err(shared::eventError(ADAPTER, "Compaction delta is missing its block or content"));
    state.compactions[*index] = delta["content"].is_null()
                                    ? std::optional<std::string>()
                                    : std::optional<std::string>(delta["content"].get<std::string>());
    return Outcome::ok(StepResult{std::move(state), {}});
  }

  const double index = streamNumberAt(event, "index").value_or(0);
  std::vector<schema::StreamEvent> events;

  if (type && *type == "text_delta") {
    const auto text = streamStringAt(delta, "text");
    if (text && !text->empty()) {
      const std::string id = "text-" + indexString(index);
      if (state.lifecycle.text.count(id) != 0)
        state.lifecycle = lifecycle::textDelta(state.lifecycle, events, id, *text);
    }
    return Outcome::ok(StepResult{std::move(state), std::move(events)});
  }

  if (type && *type == "thinking_delta") {
    const auto thinking = streamStringAt(delta, "thinking");
    if (thinking && !thinking->empty()) {
      const std::string id = "reasoning-" + indexString(index);
      if (state.lifecycle.reasoning.count(id) != 0)
        state.lifecycle = lifecycle::reasoningDelta(state.lifecycle, events, id, *thinking);
    }
    return Outcome::ok(StepResult{std::move(state), std::move(events)});
  }

  if (type && *type == "signature_delta") {
    const auto signature = streamStringAt(delta, "signature");
    if (signature) {
      const std::string id = "reasoning-" + indexString(index);
      if (state.lifecycle.reasoning.count(id) != 0) {
        SignatureState &current = state.reasoningSignatures[index];
        current.signature = current.streamed ? current.signature + *signature : *signature;
        current.streamed = true;
      }
    }
    return Outcome::ok(StepResult{std::move(state), {}});
  }

  if (type && *type == "input_json_delta") {
    const auto eventIndex = streamNumberAt(event, "index");
    if (!eventIndex) return Outcome::ok(StepResult{std::move(state), {}});
    const auto partial = streamStringAt(delta, "partial_json");
    if (!partial || partial->empty()) return Outcome::ok(StepResult{std::move(state), {}});
    if (state.tools.count(*eventIndex) == 0) return Outcome::ok(StepResult{std::move(state), {}});
    auto appended = tool_stream::appendExisting(ADAPTER, state.tools, *eventIndex, *partial,
                                                "Anthropic Messages tool argument delta is missing its tool call");
    if (!appended) return Outcome::err(appended.error());
    auto outcome = std::move(appended).value();
    if (!outcome.events.empty()) state.lifecycle = lifecycle::start(state.lifecycle);
    for (auto &produced : outcome.events) events.push_back(std::move(produced));
    state.tools = std::move(outcome.tools);
    return Outcome::ok(StepResult{std::move(state), std::move(events)});
  }

  return Outcome::ok(StepResult{std::move(state), {}});
}

lazycode::Result<StepResult, schema::AIError> onContentBlockStop(StreamParserState state,
                                                                const Json &event) {
  using Outcome = lazycode::Result<StepResult, schema::AIError>;
  const auto index = streamNumberAt(event, "index");
  if (!index) return Outcome::ok(StepResult{std::move(state), {}});
  std::vector<schema::StreamEvent> events;

  if (state.compactions.count(*index) != 0) {
    const auto content = state.compactions[*index];
    state.compactions.erase(*index);
    state.lifecycle = lifecycle::start(state.lifecycle);
    schema::SummaryCompactionPart part;
    part.provider = state.provider;
    part.text = content;
    events.push_back(schema::stream_event::compaction(schema::CompactionPart(std::move(part))));
    return Outcome::ok(StepResult{std::move(state), std::move(events)});
  }

  auto finished = tool_stream::finish(ADAPTER, state.tools, *index);
  if (!finished) return Outcome::err(finished.error());
  auto outcome = std::move(finished).value();
  const auto signature = state.reasoningSignatures.count(*index) != 0
                             ? std::optional<std::string>(state.reasoningSignatures.at(*index).signature)
                             : std::nullopt;
  if (!outcome.events.empty()) {
    state.lifecycle = lifecycle::start(state.lifecycle);
  } else {
    state.lifecycle = lifecycle::textEnd(state.lifecycle, events, "text-" + indexString(*index));
    std::optional<schema::NativeMetadata> metadata;
    if (signature) metadata = nativeMetadata(state.metadataKey, Json{{"signature", *signature}});
    state.lifecycle =
        lifecycle::reasoningEnd(state.lifecycle, events, "reasoning-" + indexString(*index), metadata);
  }
  for (auto &produced : outcome.events) events.push_back(std::move(produced));
  state.tools = std::move(outcome.tools);
  state.reasoningSignatures.erase(*index);
  return Outcome::ok(StepResult{std::move(state), std::move(events)});
}

StepResult onMessageDelta(StreamParserState state, const Json &event) {
  const Json *delta = member(event, "delta");
  state.usage = mergeStreamUsage(state.usage, mapStreamUsage(member(event, "usage"), state.metadataKey, &event),
                                 state.metadataKey);
  const auto stopReason = delta != nullptr ? streamStringAt(*delta, "stop_reason") : std::nullopt;
  if (!stopReason) return {std::move(state), {}};

  std::optional<schema::NativeMetadata> finishMetadata;
  const auto stopSequence = delta != nullptr ? streamStringAt(*delta, "stop_sequence") : std::nullopt;
  if (stopSequence) finishMetadata = nativeMetadata(state.metadataKey, Json{{"stopSequence", *stopSequence}});
  else if (state.pendingFinish) finishMetadata = state.pendingFinish->native;

  std::optional<std::string> category;
  std::optional<std::string> explanation;
  if (delta != nullptr) {
    if (const Json *details = member(*delta, "stop_details"); details != nullptr && details->is_object()) {
      if (const Json *value = member(*details, "category"); value != nullptr && value->is_string())
        category = value->get<std::string>();
      if (const Json *value = member(*details, "explanation"); value != nullptr && value->is_string())
        explanation = value->get<std::string>();
    }
  }
  const bool hasCategory = category && !category->empty();
  const bool hasExplanation = explanation && !explanation->empty();
  std::optional<std::string> detail;
  if (hasExplanation && hasCategory) detail = *explanation + " (" + *category + ")";
  else if (hasExplanation) detail = explanation;
  else detail = category;

  PendingFinish pending;
  pending.details.reason = mapStreamFinishReason(*stopReason);
  pending.details.raw = *stopReason;
  pending.details.detail = detail;
  pending.native = finishMetadata;
  state.pendingFinish = std::move(pending);
  return {std::move(state), {}};
}

lazycode::Result<StepResult, schema::AIError> onMessageStop(StreamParserState state) {
  using Outcome = lazycode::Result<StepResult, schema::AIError>;
  if (!state.compactions.empty())
    return Outcome::err(shared::eventError(ADAPTER, "Response ended with an incomplete compaction block"));
  auto finished = tool_stream::finishAll(ADAPTER, state.tools);
  if (!finished) return Outcome::err(finished.error());
  auto outcome = std::move(finished).value();
  std::vector<schema::StreamEvent> events;
  if (!outcome.events.empty()) state.lifecycle = lifecycle::start(state.lifecycle);
  for (auto &produced : outcome.events) events.push_back(std::move(produced));
  for (const auto &[index, reasoning] : state.reasoningSignatures)
    state.lifecycle = lifecycle::reasoningEnd(state.lifecycle, events, "reasoning-" + indexString(index),
                                              nativeMetadata(state.metadataKey,
                                                             Json{{"signature", reasoning.signature}}));
  schema::Finish input;
  if (state.pendingFinish) {
    input.reason = state.pendingFinish->details.reason;
    input.raw = state.pendingFinish->details.raw;
    input.detail = state.pendingFinish->details.detail;
    input.native = state.pendingFinish->native;
  } else {
    input.reason = schema::FinishReason::unknown;
  }
  input.usage = state.usage;
  state.lifecycle = lifecycle::finish(state.lifecycle, events, std::move(input));
  state.tools = std::move(outcome.tools);
  return Outcome::ok(StepResult{std::move(state), std::move(events)});
}

// The raw `native.thinking` before decoding, for capability inference.
bool rawThinkingOff(const std::optional<schema::NativeOptions> &native) {
  if (!native || !native->is_object()) return false;
  const Json *thinking = member(*native, "thinking");
  if (thinking == nullptr || !thinking->is_object()) return false;
  const auto type = streamStringAt(*thinking, "type");
  return type && (*type == "disabled" || *type == "between_tools");
}

// Per-turn effort started with Claude Opus 5 and every Claude 5.1 model;
// later versions of any family inherit it.
bool supportsEffortUpdates(const route::Request &request) {
  if (rawThinkingOff(request.native)) return false;
  if (request.model.language && request.model.language->capabilities &&
      request.model.language->capabilities->reasoning &&
      request.model.language->capabilities->reasoning->updates)
    return *request.model.language->capabilities->reasoning->updates;
  const auto version = utils::claude_model::claudeVersion(request.model.id);
  if (!version) return false;
  if (version->family == "opus" && version->major >= 5) return true;
  return version->major > 5 || (version->major == 5 && version->minor >= 1);
}

}  // namespace

lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  auto parsed = shared::parseJson(ADAPTER, frame, "Invalid anthropic/messages stream event");
  if (!parsed) return Outcome::err(parsed.error());
  Json event = std::move(parsed).value();
  if (!event.is_object()) return Outcome::err(invalidStreamEvent(event));
  if (!event.contains("type")) {
    event["type"] = event.contains("error") && !event["error"].is_null() ? "error" : "ignored";
    return Outcome::ok(std::move(event));
  }
  if (!event["type"].is_string()) return Outcome::err(invalidStreamEvent(event));
  if (event.contains("index") && !event["index"].is_number())
    return Outcome::err(invalidStreamEvent(event));
  if (event.contains("message")) {
    if (!event["message"].is_object()) return Outcome::err(invalidStreamEvent(event));
    if (event["message"].contains("usage") && !validUsage(event["message"]["usage"]))
      return Outcome::err(invalidStreamEvent(event));
  }
  if (event.contains("usage") && !validUsage(event["usage"])) return Outcome::err(invalidStreamEvent(event));
  if (event.contains("error")) {
    if (!event["error"].is_object()) return Outcome::err(invalidStreamEvent(event));
    for (const char *key : {"type", "message"})
      if (const Json *value = member(event["error"], key); value != nullptr && !value->is_string())
        return Outcome::err(invalidStreamEvent(event));
  }
  return Outcome::ok(std::move(event));
}

Json initialState(const route::Request &request) {
  StreamParserState state;
  state.provider = request.model.provider;
  state.metadataKey = metadataKeyOf(request);
  state.lifecycle = lifecycle::initial();
  return encodeStreamState(state);
}

asio::awaitable<lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>> step(
    const Json &stateJson, const Json &event) {
  using Outcome = lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>;
  const auto done = [](const StreamParserState &state, std::vector<schema::StreamEvent> events) {
    return Outcome::ok(std::make_pair(encodeStreamState(state), std::move(events)));
  };
  StreamParserState state = decodeStreamState(stateJson);
  const std::string type = event.is_object() ? event.value("type", std::string()) : std::string();
  if (SSE_EVENTS.count(type) == 0) co_return done(state, {});

  if (type != "content_block_start") {
    const Json *block = member(event, "content_block");
    if (block != nullptr && !validBlock(*block)) co_return Outcome::err(invalidStreamEvent(event));
  }
  if (type != "content_block_delta") {
    const Json *delta = member(event, "delta");
    if (delta != nullptr && !validDelta(*delta)) co_return Outcome::err(invalidStreamEvent(event));
  }

  if (type == "message_start") {
    auto result = onMessageStart(std::move(state), event);
    co_return done(result.first, std::move(result.second));
  }
  if (type == "content_block_start") {
    const Json *block = member(event, "content_block");
    if (block == nullptr || !block->is_object()) co_return Outcome::err(invalidStreamEvent(event));
    const auto blockType = streamStringAt(*block, "type");
    if (!blockType) co_return Outcome::err(invalidStreamEvent(event));
    if (*blockType == "compaction") {
      const auto index = streamNumberAt(event, "index");
      if (!index || !block->contains("content") ||
          !((*block)["content"].is_string() || (*block)["content"].is_null()))
        co_return Outcome::err(invalidStreamEvent(event));
      state.compactions[*index] =
          (*block)["content"].is_null() ? std::optional<std::string>()
                                       : std::optional<std::string>((*block)["content"].get<std::string>());
      co_return done(state, {});
    }
    if (STREAM_BLOCK_TYPES.count(*blockType) == 0 && !isServerToolResultType(*blockType))
      co_return done(state, {});
    if (!validBlock(*block)) co_return Outcome::err(invalidStreamEvent(event));
    if (*blockType == "tool_use" || *blockType == "server_tool_use") {
      const auto index = streamNumberAt(event, "index");
      if (!index)
        co_return Outcome::err(shared::eventError(ADAPTER, "Anthropic " + *blockType + " missing index"));
      const auto id = streamStringAt(*block, "id");
      if (!id || id->empty())
        co_return Outcome::err(shared::eventError(
            ADAPTER, "Anthropic tool_use missing id at index " + indexString(*index)));
    }
    auto result = onContentBlockStart(std::move(state), event);
    co_return done(result.first, std::move(result.second));
  }
  if (type == "content_block_delta") {
    const Json *delta = member(event, "delta");
    if (delta == nullptr || !delta->is_object()) co_return Outcome::err(invalidStreamEvent(event));
    const auto deltaType = streamStringAt(*delta, "type");
    if (deltaType && STREAM_DELTA_TYPES.count(*deltaType) == 0) co_return done(state, {});
    if (!validDelta(*delta)) co_return Outcome::err(invalidStreamEvent(event));
    auto result = onContentBlockDelta(std::move(state), event);
    if (!result) co_return Outcome::err(result.error());
    auto value = std::move(result).value();
    co_return done(value.first, std::move(value.second));
  }
  if (type == "content_block_stop") {
    auto result = onContentBlockStop(std::move(state), event);
    if (!result) co_return Outcome::err(result.error());
    auto value = std::move(result).value();
    co_return done(value.first, std::move(value.second));
  }
  if (type == "message_delta") {
    const Json *delta = member(event, "delta");
    if (delta == nullptr || !validDelta(*delta)) co_return Outcome::err(invalidStreamEvent(event));
    const auto stopReason = streamStringAt(*delta, "stop_reason");
    if (stopReason && *stopReason == "schema_enforcement_failed") {
      schema::Provider failure;
      failure.message = "Anthropic Messages stopped with schema_enforcement_failed";
      failure.body = lazycode::ai::utils::json::encodeJson(event);
      failure.code = "schema_enforcement_failed";
      failure.problem = schema::ProviderProblem::incomplete_stream;
      co_return Outcome::err(schema::AIError{failure, std::nullopt});
    }
    auto result = onMessageDelta(std::move(state), event);
    co_return done(result.first, std::move(result.second));
  }
  if (type == "message_stop") {
    auto result = onMessageStop(std::move(state));
    if (!result) co_return Outcome::err(result.error());
    auto value = std::move(result).value();
    co_return done(value.first, std::move(value.second));
  }
  if (type == "error") {
    provider_error::ProviderFailure failure;
    failure.message = providerErrorMessage(event);
    failure.rawBody = lazycode::ai::utils::json::encodeJson(event);
    co_return Outcome::err(schema::AIError{provider_error::classifyProviderFailure(failure), std::nullopt});
  }
  co_return done(state, {});
}

route::LanguageProtocol protocol() {
  route::LanguageProtocol out;
  out.id = ADAPTER;
  out.nativeKeys = nativeKeys;
  out.body.from = [](const route::Request &request) { return fromRequest(request); };
  out.stream.event = [](const std::string &frame) { return decodeEvent(frame); };
  out.stream.initial = [](const route::Request &request) { return initialState(request); };
  out.stream.step = [](const Json &state, const Json &event) { return step(state, event); };
  out.supportsEffortUpdates = supportsEffortUpdates;
  ToolUpdateEncoding updates;
  updates.kinds = {"add", "remove", "replace"};
  // A held marker is released just before the next assistant message, where
  // Anthropic only accepts a native system message after a user message or
  // tool result; a marker that would land elsewhere folds.
  updates.placeable = [](const route::Request &request, size_t index) {
    if (!supportsNativeSystemUpdates(request)) return false;
    size_t end = request.messages.size();
    for (size_t at = index + 1; at < request.messages.size(); ++at) {
      if (schema::role(request.messages[at]) == "assistant") {
        end = at;
        break;
      }
    }
    for (size_t at = end; at > 0; --at) {
      const std::string_view role = schema::role(request.messages[at - 1]);
      if (role != "system") return role == "user" || role == "tool";
    }
    return false;
  };
  out.toolUpdates = std::move(updates);
  return route::protocol::make(out);
}

namespace {


bool hasContentBlockType(const Json &message, const char *type) {
  const Json *content = member(message, "content");
  if (content == nullptr || !content->is_array()) return false;
  for (const auto &block : *content) {
    if (!block.is_object()) continue;
    const Json *value = member(block, "type");
    if (value != nullptr && value->is_string() && value->get<std::string>() == type) return true;
  }
  return false;
}

std::vector<std::string> requiredBetaHeaders(const Json &body) {
  // Always request interleaved thinking: the API accepts the header on any
  // model and ignores it where unsupported, while manual-thinking models need
  // it for thinking between tool calls.
  std::vector<std::string> betas{"interleaved-thinking-2025-05-14"};

  const Json *context = member(body, "context_management");
  const Json *edits = context != nullptr ? member(*context, "edits") : nullptr;
  const bool requestsCompaction = edits != nullptr && edits->is_array() && !edits->empty();

  bool replaysCompaction = false;
  bool hasOutputUpdate = false;
  bool hasToolsUpdate = false;
  const Json *messages = member(body, "messages");
  if (messages != nullptr && messages->is_array()) {
    for (const auto &message : *messages) {
      if (hasContentBlockType(message, "compaction")) replaysCompaction = true;
      const Json *role = member(message, "role");
      if (role == nullptr || !role->is_string() || role->get<std::string>() != "system") continue;
      if (member(message, "output_config") != nullptr) hasOutputUpdate = true;
      if (hasContentBlockType(message, "tool_addition") || hasContentBlockType(message, "tool_removal"))
        hasToolsUpdate = true;
    }
  }
  if (requestsCompaction || replaysCompaction) betas.push_back("compact-2026-01-12");
  if (hasOutputUpdate) betas.push_back("mid-conversation-output-config-2026-07-01");
  if (hasToolsUpdate) betas.push_back("inline-tools-2026-09-15");

  const Json *speed = member(body, "speed");
  if (speed != nullptr && !speed->is_null()) betas.push_back("fast-mode-2026-02-01");

  const Json *thinking = member(body, "thinking");
  if (thinking != nullptr && thinking->is_object()) {
    const Json *type = member(*thinking, "type");
    const bool off =
        type != nullptr && type->is_string() &&
        (type->get<std::string>() == "disabled" || type->get<std::string>() == "between_tools");
    if (!off) {
      const Json *binding = member(*thinking, "block_binding");
      if (binding != nullptr && !binding->is_null())
        betas.push_back(std::string(utils::claude_model::THINKING_BINDING_BETA));
      const Json *display = member(*thinking, "display");
      if (display != nullptr && display->is_string() && display->get<std::string>() == "titles")
        betas.push_back(std::string(utils::claude_model::THINKING_TITLES_BETA));
    }
  }
  return betas;
}

void mergeRequiredBetas(route::transport::TransportPrepareInput &input, const std::vector<std::string> &required) {
  if (required.empty()) return;
  if (!input.request.http) input.request.http = schema::RequestHttpOptions{};
  if (!input.request.http->headers) input.request.http->headers = std::map<std::string, std::string>{};
  auto &headers = *input.request.http->headers;

  std::vector<std::string> betas;
  std::set<std::string> seen;
  const auto add = [&](const std::string &beta) {
    if (beta.empty() || !seen.insert(beta).second) return;
    betas.push_back(beta);
  };
  std::vector<std::string> keys;
  for (const auto &[key, value] : headers)
    if (lowercased(key) == "anthropic-beta") keys.push_back(key);
  for (const auto &key : keys) {
    const auto value = headers.at(key);
    size_t start = 0;
    while (start <= value.size()) {
      const size_t comma = value.find(',', start);
      const std::string item =
          value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
      const size_t begin = item.find_first_not_of(" \t");
      const size_t end = item.find_last_not_of(" \t");
      if (begin != std::string::npos) add(item.substr(begin, end - begin + 1));
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
  }
  for (const auto &beta : required) add(beta);
  for (const auto &key : keys) headers.erase(key);

  std::string joined;
  for (const auto &beta : betas) {
    if (!joined.empty()) joined += ",";
    joined += beta;
  }
  headers["anthropic-beta"] = std::move(joined);
}

}  // namespace

api::LanguageApi api() {
  route::transport::HttpJsonInput<std::string> transportInput{route::framing::sseEvents(SSE_EVENTS)};
  auto httpTransport = route::transport::httpJson<std::string>(transportInput);
  route::LanguageTransport transport = httpTransport.transport;
  auto basePrepare = transport.prepare;
  transport.prepare = [basePrepare](const route::transport::TransportPrepareInput &prepareInput) {
    const auto requiredBetas = requiredBetaHeaders(prepareInput.body);
    if (requiredBetas.empty()) return basePrepare(prepareInput);
    route::transport::TransportPrepareInput next = prepareInput;
    mergeRequiredBetas(next, requiredBetas);
    return basePrepare(next);
  };

  route::HttpInput input;
  input.name = "messages";
  input.protocol = protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(
      route::endpoint::EndpointPart<route::WireJson, route::Request>(
          [](const route::endpoint::EndpointInput<route::WireJson, route::Request> &endpointInput) {
            return endpointInput.request.model.provider == "anthropic"
                       ? std::string(PATH) + "?beta=true"
                       : std::string(PATH);
          }));
  input.transport = std::move(transport);
  input.headers = [](const route::Request &) {
    return std::map<std::string, std::string>{{"anthropic-version", "2023-06-01"}};
  };
  auto out = route::http(std::move(input));
  out.capabilities = schema::Capabilities{.cache = schema::Capabilities::Cache{.explicit_ = true}};
  return out;
}

// Messages over plain HTTP+SSE (no beta-header transport), for compatible
// hosts. `headers` defaults to the Anthropic version header; pass a function
// returning an empty record to send none.
api::LanguageApi compatibleApi(std::optional<route::LanguageProtocol> override,
                               std::optional<std::function<std::map<std::string, std::string>()>> headers) {
  route::HttpInput input;
  input.name = "messages";
  input.protocol = override ? *override : protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(std::string(PATH));
  input.framing = route::framing::sseEvents(SSE_EVENTS);
  if (headers) {
    const auto header = *headers;
    input.headers = [header](const route::Request &) { return header(); };
  } else {
    input.headers = [](const route::Request &) {
      return std::map<std::string, std::string>{{"anthropic-version", "2023-06-01"}};
    };
  }
  auto out = route::http(std::move(input));
  out.capabilities = schema::Capabilities{.cache = schema::Capabilities::Cache{.explicit_ = true}};
  return out;
}

}  // namespace lazycode::ai::protocols::anthropic_messages
