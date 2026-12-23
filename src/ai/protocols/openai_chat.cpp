#include "ai/protocols/openai_chat.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/cache_policy.hpp"
#include "ai/effort_updates.hpp"
#include "ai/media.hpp"
#include "ai/protocols/openai_freeform.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/protocols/utils/open_responses_options.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::protocols::openai_chat {

namespace {

using CacheControl = utils::cache::CacheControl;
using CustomMap = std::map<std::string, openai_freeform::Custom>;

const std::set<std::string> RESERVED_REASONING_FIELDS = {"role", "content", "refusal", "tool_calls"};

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

const Json *nativeField(const std::optional<schema::NativeMetadata> &native, const std::string &key,
                        const char *name) {
  if (!native) return nullptr;
  const Json *entry = member(*native, key.c_str());
  return entry == nullptr ? nullptr : member(*entry, name);
}

Json cacheJson(const CacheControl &value) {
  Json out{{"type", value.type}};
  if (value.ttl) out["ttl"] = *value.ttl;
  return out;
}

Json textContent(const std::string &text, const std::optional<CacheControl> &cacheControl) {
  Json out{{"type", "text"}, {"text", text}};
  if (cacheControl) out["cache_control"] = cacheJson(*cacheControl);
  return out;
}

struct MessageLoweringOptions : LoweringOptions {
  std::string metadataKey;
  std::optional<bool> requireAssistantContent;
  CustomMap custom;
};

// --- tools ------------------------------------------------------------------

Json lowerTool(const schema::ToolDefinition &tool, const LoweringOptions &options, bool supportsStrictMode,
               const std::optional<openai_freeform::Custom> &custom) {
  Json out = Json::object();
  if (custom) {
    const auto grammar = openai_freeform::grammar(*custom);
    out["type"] = "custom";
    Json format = grammar ? Json{{"type", "grammar"},
                                 {"grammar", {{"syntax", grammar->syntax}, {"definition", grammar->definition}}}}
                          : Json{{"type", "text"}};
    out["custom"] = Json{{"name", tool.name},
                         {"description", openai_freeform::description(tool, *custom)},
                         {"format", std::move(format)}};
  } else {
    out["type"] = "function";
    Json function = Json{{"name", tool.name},
                         {"description", tool.description},
                         {"parameters", tool.inputSchema}};
    if (supportsStrictMode) function["strict"] = false;
    out["function"] = std::move(function);
  }
  if (const auto cacheControl = options.cacheControl ? options.cacheControl(tool.cache) : std::nullopt)
    out["cache_control"] = cacheJson(*cacheControl);
  return out;
}

Json lowerToolChoice(const schema::ToolChoice &choice, const CustomMap &custom) {
  return shared::matchToolChoice<Json>(
      choice, [] { return Json("auto"); }, [] { return Json("none"); }, [] { return Json("required"); },
      [&](const std::string &name) -> Json {
        if (custom.count(name) != 0) return Json{{"type", "custom"}, {"custom", {{"name", name}}}};
        return Json{{"type", "function"}, {"function", {{"name", name}}}};
      });
}

Json decodeExtraContent(const Json *value) {
  if (value == nullptr || !value->is_object()) return Json();
  const Json *google = member(*value, "google");
  if (google == nullptr || !google->is_object()) return Json();
  const Json *signature = member(*google, "thought_signature");
  if (signature == nullptr || !signature->is_string()) return Json();
  return Json{{"google", {{"thought_signature", *signature}}}};
}

Json lowerToolCall(const schema::ToolCallPart &part, const MessageLoweringOptions &options) {
  const auto custom = options.custom.find(part.name);
  const std::string id = options.toolCallID ? options.toolCallID(part.id) : part.id;
  if (custom != options.custom.end()) {
    std::optional<Json> header;
    if (const Json *saved = nativeField(part.native, options.metadataKey, "header")) header = *saved;
    return Json{{"id", id},
                {"type", "custom"},
                {"custom", {{"name", part.name},
                            {"input", openai_freeform::toRaw(custom->second, part.input, header)}}}};
  }
  Json out{{"id", id},
           {"type", "function"},
           {"function", {{"name", part.name},
                         {"arguments", lazycode::ai::utils::json::encodeJson(part.input.is_null() ? Json::object() : part.input)}}}};
  if (Json extra = decodeExtraContent(nativeField(part.native, options.metadataKey, "extraContent"));
      !extra.is_null())
    out["extra_content"] = std::move(extra);
  return out;
}

// --- media ------------------------------------------------------------------

std::string audioFormat(const std::string &mime) {
  std::string subtype = mime.rfind("audio/", 0) == 0 ? mime.substr(6) : mime;
  if (const auto semicolon = subtype.find(';'); semicolon != std::string::npos) subtype = subtype.substr(0, semicolon);
  const auto first = subtype.find_first_not_of(" \t");
  const auto last = subtype.find_last_not_of(" \t");
  subtype = first == std::string::npos ? "" : subtype.substr(first, last - first + 1);
  if (subtype.rfind("x-", 0) == 0) subtype = subtype.substr(2);
  if (subtype == "mpeg") return "mp3";
  if (subtype == "wave" || subtype == "vnd.wave") return "wav";
  return subtype;
}

lazycode::Result<Json, schema::AIError> lowerMedia(const schema::MediaPart &part, const LoweringOptions &options) {
  using MediaOutcome = lazycode::Result<Json, schema::AIError>;
  const auto &asset = part.media;
  if (asset.kind() == media::Kind::audio) {
    auto inline_ = shared::requireInlineMedia("OpenAI Chat", asset);
    if (!inline_) return MediaOutcome::err(inline_.error());
    const std::string data = options.audioData == std::optional<std::string>("data-url")
                                 ? inline_.value().dataUrl
                                 : inline_.value().base64;
    return MediaOutcome::ok(
        Json{{"type", "input_audio"}, {"input_audio", {{"data", data}, {"format", audioFormat(asset.mediaType)}}}});
  }
  std::string lower = asset.mediaType;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower == "application/pdf") {
    auto inline_ = shared::requireInlineMedia("OpenAI Chat", asset);
    if (!inline_) return MediaOutcome::err(inline_.error());
    return MediaOutcome::ok(Json{{"type", "file"},
                                 {"file", {{"filename", part.filename.value_or("document.pdf")},
                                           {"file_data", inline_.value().dataUrl}}}});
  }
  if (asset.kind() != media::Kind::image && asset.kind() != media::Kind::video)
    return MediaOutcome::err(
        shared::invalidRequest("OpenAI Chat does not support media type " + asset.mediaType));
  std::string url;
  if (const auto remote = shared::mediaUrl(asset)) {
    url = *remote;
  } else {
    auto inline_ = shared::requireInlineMedia("OpenAI Chat", asset);
    if (!inline_) return MediaOutcome::err(inline_.error());
    url = inline_.value().dataUrl;
  }
  if (asset.kind() == media::Kind::video) return MediaOutcome::ok(Json{{"type", "video_url"}, {"video_url", {{"url", url}}}});
  return MediaOutcome::ok(Json{{"type", "image_url"}, {"image_url", {{"url", url}}}});
}

// --- reasoning --------------------------------------------------------------

std::optional<std::string> reasoningField(const schema::ReasoningPart &part, const std::string &metadataKey) {
  const Json *field = nativeField(part.native, metadataKey, "reasoningField");
  if (field == nullptr || !field->is_string()) return std::nullopt;
  return field->get<std::string>();
}

bool isKimiDetail(const Json &detail) {
  if (!detail.is_object() || !detail.contains("type") || !detail["type"].is_string()) return false;
  const auto type = detail["type"].get<std::string>();
  return type == "summary" || type == "encrypted";
}

// A detail the union accepts: a known OpenRouter dialect entry or a Kimi
// summary/encrypted entry.
std::optional<Json> knownReasoningDetail(const Json &detail) {
  if (!detail.is_object() || !detail.contains("type") || !detail["type"].is_string()) return std::nullopt;
  const auto type = detail["type"].get<std::string>();
  if (type == "reasoning.text" || type == "reasoning.summary" || type == "reasoning.encrypted")
    return std::optional<Json>(detail);
  if (type == "summary" && detail.contains("summary") && detail["summary"].is_string())
    return std::optional<Json>(detail);
  if (type == "encrypted" && detail.contains("encrypted") && detail["encrypted"].is_string())
    return std::optional<Json>(detail);
  return std::nullopt;
}

std::vector<Json> knownReasoningDetails(const std::vector<Json> &details) {
  std::vector<Json> out;
  for (const auto &detail : details)
    if (auto known = knownReasoningDetail(detail)) out.push_back(std::move(*known));
  return out;
}

// Kimi rejects its stream-only `index` on requests.
Json lowerReasoningDetail(const Json &detail) {
  const std::string type = detail.value("type", "");
  if (type == "summary") return Json{{"type", type}, {"summary", detail["summary"]}};
  if (type == "encrypted") return Json{{"type", type}, {"encrypted", detail["encrypted"]}};
  return detail;
}

std::optional<Json> reasoningDetails(const std::vector<schema::ReasoningPart> &parts, const std::string &metadataKey) {
  std::vector<Json> observed;
  bool any = false;
  for (const auto &part : parts) {
    const Json *details = nativeField(part.native, metadataKey, "reasoningDetails");
    if (details == nullptr || !details->is_array()) continue;
    any = true;
    for (const auto &detail : *details) observed.push_back(detail);
  }
  if (!any) return std::nullopt;
  Json out = Json::array();
  for (const auto &detail : knownReasoningDetails(observed)) out.push_back(lowerReasoningDetail(detail));
  return out;
}

// Interleaved reasoning yields one opaque value per segment; like the Copilot
// VS Code client, replay the latest one with the concatenated reasoning text.
std::optional<std::string> reasoningOpaque(const std::vector<schema::ReasoningPart> &parts,
                                          const std::string &metadataKey) {
  std::optional<std::string> out;
  for (const auto &part : parts) {
    const Json *value = nativeField(part.native, metadataKey, "reasoningOpaque");
    if (value != nullptr && value->is_string()) out = value->get<std::string>();
  }
  return out;
}

// --- message lowering -------------------------------------------------------

lazycode::Result<Json, schema::AIError> lowerUserMessage(const schema::UserMessage &message,
                                                        const MessageLoweringOptions &options) {
  using MessageOutcome = lazycode::Result<Json, schema::AIError>;
  Json content = Json::array();
  bool collapse = true;
  std::string joined;
  for (const auto &part : message.content) {
    if (const auto *text = std::get_if<schema::TextPart>(&part)) {
      const auto cacheControl = options.cacheControl ? options.cacheControl(text->cache) : std::nullopt;
      content.push_back(textContent(text->text, cacheControl));
      if (cacheControl) collapse = false;
      joined += text->text;
      continue;
    }
    collapse = false;
    auto lowered = lowerMedia(std::get<schema::MediaPart>(part), options);
    if (!lowered) return MessageOutcome::err(lowered.error());
    content.push_back(std::move(lowered).value());
  }
  if (collapse) return MessageOutcome::ok(Json{{"role", "user"}, {"content", joined}});
  return MessageOutcome::ok(Json{{"role", "user"}, {"content", std::move(content)}});
}

lazycode::Result<Json, schema::AIError> lowerAssistantMessage(const schema::AssistantMessage &message,
                                                              const std::optional<std::string> &configuredField,
                                                              bool requireReasoning,
                                                              const MessageLoweringOptions &options) {
  using MessageOutcome = lazycode::Result<Json, schema::AIError>;
  Json content = Json::array();
  bool anyCacheControl = false;
  std::vector<schema::ReasoningPart> reasoning;
  Json toolCalls = Json::array();
  for (const auto &part : message.content) {
    if (const auto *text = std::get_if<schema::TextPart>(&part)) {
      const auto cacheControl = options.cacheControl ? options.cacheControl(text->cache) : std::nullopt;
      if (cacheControl) anyCacheControl = true;
      content.push_back(textContent(text->text, cacheControl));
      continue;
    }
    if (const auto *thought = std::get_if<schema::ReasoningPart>(&part)) {
      reasoning.push_back(*thought);
      continue;
    }
    if (const auto *call = std::get_if<schema::ToolCallPart>(&part)) {
      toolCalls.push_back(lowerToolCall(*call, options));
      continue;
    }
    return MessageOutcome::err(
        shared::unsupportedContent("OpenAI Chat", "assistant", {"text", "reasoning", "tool-call"}));
  }

  std::string text;
  for (const auto &part : reasoning) text += part.text;
  const auto details = reasoningDetails(reasoning, options.metadataKey);
  std::optional<std::string> observedField;
  for (const auto &part : reasoning)
    if (const auto field = reasoningField(part, options.metadataKey); field && !observedField) observedField = field;
  bool fullyStructured = true;
  for (const auto &part : reasoning) {
    const Json *list = nativeField(part.native, options.metadataKey, "reasoningDetails");
    fullyStructured = fullyStructured && list != nullptr && list->is_array();
  }

  std::optional<std::string> field;
  if (configuredField && (requireReasoning || !reasoning.empty()))
    field = configuredField;
  else if (reasoning.empty())
    field = requireReasoning ? std::optional<std::string>("reasoning_content") : std::nullopt;
  else if (observedField)
    field = observedField;
  else if (!fullyStructured || requireReasoning)
    field = "reasoning_content";
  else if (details) {
    for (const auto &detail : *details)
      if (isKimiDetail(detail)) {
        field = "reasoning_content";
        break;
      }
  }

  const auto opaque = reasoningOpaque(reasoning, options.metadataKey);
  std::optional<std::string> reasoningText;
  if (reasoning.empty() || (opaque && text.empty()))
    reasoningText = requireReasoning ? std::optional<std::string>("") : std::nullopt;
  else
    reasoningText = text;

  const bool replaysStructured = !configuredField || *configuredField == "reasoning_details";
  Json result = Json::object();
  result["role"] = "assistant";
  if (anyCacheControl)
    result["content"] = content;
  else if (content.empty() && !toolCalls.empty())
    result["content"] = options.requireAssistantContent.value_or(false) ? Json("") : Json();
  else {
    std::string joined;
    for (const auto &part : content) joined += part.value("text", "");
    result["content"] = joined;
  }
  if (!toolCalls.empty()) result["tool_calls"] = std::move(toolCalls);
  if (details && (replaysStructured || options.replayReasoningDetails)) result["reasoning_details"] = *details;
  if (opaque && replaysStructured) result["reasoning_opaque"] = *opaque;
  if (field && reasoningText && *field != "reasoning_details") result[*field] = *reasoningText;
  return MessageOutcome::ok(std::move(result));
}

Json toolMessage(const std::string &toolCallID, const std::string &text,
                 const std::optional<CacheControl> &cacheControl) {
  Json out{{"role", "tool"}, {"tool_call_id", toolCallID}};
  out["content"] = cacheControl ? Json::array({textContent(text, cacheControl)}) : Json(text);
  return out;
}

struct LoweredTools {
  Json messages = Json::array();
  Json attachments = Json::array();
};

lazycode::Result<LoweredTools, schema::AIError> lowerToolMessages(const schema::ToolMessage &message,
                                                                 const MessageLoweringOptions &options) {
  using ToolsOutcome = lazycode::Result<LoweredTools, schema::AIError>;
  LoweredTools out;
  for (const auto &part : message.content) {
    const std::string id = options.toolCallID ? options.toolCallID(part.id) : part.id;
    const auto cacheControl = options.cacheControl ? options.cacheControl(part.cache) : std::nullopt;
    const auto *content = std::get_if<schema::ToolResultContent>(&part.result);
    if (content == nullptr) {
      out.messages.push_back(toolMessage(id, shared::toolResultText(part), cacheControl));
      continue;
    }
    std::string text;
    for (const auto &item : content->value) {
      const auto *textItem = std::get_if<lazycode::schema::tool::TextContent>(&item);
      if (textItem == nullptr) continue;
      if (!text.empty()) text += "\n";
      text += textItem->text;
    }
    out.messages.push_back(toolMessage(id, text, cacheControl));
    for (const auto &item : content->value) {
      const auto *file = std::get_if<lazycode::schema::tool::FileContent>(&item);
      if (file == nullptr) continue;
      auto lowered = lowerMedia(shared::toolFileMedia(*file), options);
      if (!lowered) return ToolsOutcome::err(lowered.error());
      Json value = std::move(lowered).value();
      if (file->name && value.value("type", "") != "file") out.attachments.push_back(textContent(*file->name, std::nullopt));
      out.attachments.push_back(std::move(value));
    }
  }
  return ToolsOutcome::ok(std::move(out));
}

Json userParts(const Json &content) {
  if (content.is_string()) return Json::array({Json{{"type", "text"}, {"text", content}}});
  return content.is_array() ? content : Json::array();
}

lazycode::Result<Json, schema::AIError> lowerMessage(const schema::Message &message,
                                                    const std::optional<std::string> &reasoningField,
                                                    bool requireReasoning,
                                                    const MessageLoweringOptions &options) {
  using MessageOutcome = lazycode::Result<Json, schema::AIError>;
  if (const auto *user = std::get_if<schema::UserMessage>(&message))
    return lowerUserMessage(*user, options);
  const auto &assistant = std::get<schema::AssistantMessage>(message);
  auto lowered = lowerAssistantMessage(assistant, reasoningField, requireReasoning, options);
  if (!lowered) return MessageOutcome::err(lowered.error());
  Json value = options.assistant ? options.assistant(assistant, lowered.value()) : lowered.value();
  return MessageOutcome::ok(std::move(value));
}

std::vector<schema::TextPart> systemUpdateText(const std::string &route, const schema::Message &message) {
  std::vector<schema::TextPart> out;
  bool supported = true;
  std::visit(
      [&](const auto &msg) {
        for (const auto &part : msg.content) {
          if constexpr (requires { std::visit([](const auto &) {}, part); }) {
            std::visit(
                [&](const auto &item) {
                  using Item = std::decay_t<decltype(item)>;
                  if constexpr (std::is_same_v<Item, schema::TextPart>)
                    out.push_back(item);
                  else
                    supported = false;
                },
                part);
          } else {
            supported = false;
          }
        }
      },
      message);
  if (!supported) throw shared::unsupportedContent(route, "system", {"text"});
  return out;
}

lazycode::Result<Json, schema::AIError> lowerMessages(const route::Request &request,
                                                     MessageLoweringOptions options) {
  using MessagesOutcome = lazycode::Result<Json, schema::AIError>;
  std::vector<Json> messages;
  if (!request.system.empty()) {
    const bool anyCache = std::any_of(request.system.begin(), request.system.end(),
                                      [](const schema::SystemPart &part) { return part.cache.has_value(); });
    if (anyCache && options.cacheControl) {
      Json content = Json::array();
      for (const auto &part : request.system)
        content.push_back(textContent(part.text, options.cacheControl(part.cache)));
      messages.push_back(Json{{"role", "system"}, {"content", std::move(content)}});
    } else {
      std::vector<std::string> texts;
      for (const auto &part : request.system) texts.push_back(part.text);
      messages.push_back(Json{{"role", "system"}, {"content", shared::joinText(texts)}});
    }
  }

  const std::string modelID = [&] {
    std::string id = request.model.id;
    std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return id;
  }();
  const std::string baseURL = [&]() -> std::string {
    if (!request.model.language || !request.model.language->api.host.baseURL) return "";
    if (const auto *fixed = std::get_if<std::string>(&*request.model.language->api.host.baseURL))
      return *fixed;
    return "";
  }();
  const auto &compatibility = request.model.language ? request.model.language->compatibility : std::nullopt;

  bool requireReasoning = compatibility && compatibility->requireReasoning
                              ? *compatibility->requireReasoning
                              : false;
  if (!compatibility || !compatibility->requireReasoning) {
    std::string lowerURL = baseURL;
    std::transform(lowerURL.begin(), lowerURL.end(), lowerURL.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    requireReasoning = (compatibility && compatibility->reasoningField.has_value()) ||
                       request.model.provider == "deepseek" || lowerURL.find("deepseek.com") != std::string::npos ||
                       modelID.find("deepseek") != std::string::npos;
  }
  const auto reasoningFieldName = compatibility ? compatibility->reasoningField : std::nullopt;
  bool mistral = false;
  for (const auto *family : {"mistral", "devstral", "codestral", "pixtral", "mixtral"})
    mistral = mistral || modelID.find(family) != std::string::npos;
  const bool nativeMidTurnSystem = request.model.language && request.model.language->capabilities &&
                                   request.model.language->capabilities->systemUpdates == true;
  options.metadataKey = request.model.language && request.model.language->api.host.metadataKey
                            ? *request.model.language->api.host.metadataKey
                            : request.model.provider;
  options.requireAssistantContent = compatibility ? compatibility->requireAssistantContent : std::nullopt;
  options.toolCallID = [mistral, modelID, &request](const std::string &id) {
    if (mistral) {
      std::string out;
      for (const char value : id)
        if (std::isalnum(static_cast<unsigned char>(value))) out += value;
      out = out.substr(0, std::min<size_t>(out.size(), 9));
      while (out.size() < 9) out += '0';
      return out;
    }
    if (modelID.find("claude") != std::string::npos) {
      std::string out = id;
      for (char &value : out)
        if (!std::isalnum(static_cast<unsigned char>(value)) && value != '_' && value != '-') value = '_';
      return out;
    }
    if (request.model.provider == "openai" || request.model.provider == "azure" || modelID.rfind("openai/", 0) == 0)
      return id.substr(0, std::min<size_t>(id.size(), 40));
    return id;
  };

  bool requireAssistantAfterTool = compatibility && compatibility->requireAssistantAfterTool
                                      ? *compatibility->requireAssistantAfterTool
                                      : mistral;
  const auto bridgeTools = [&] {
    if (!requireAssistantAfterTool || messages.empty()) return;
    const Json *previous = member(messages.back(), "role");
    if (previous == nullptr || *previous != "tool") return;
    messages.push_back(Json{{"role", "assistant"}, {"content", "Done."}});
  };
  const auto pushUser = [&](Json next) {
    if (!requireAssistantAfterTool || messages.empty()) {
      messages.push_back(std::move(next));
      return;
    }
    Json &previous = messages.back();
    const Json *previousRole = member(previous, "role");
    const Json *nextRole = member(next, "role");
    if (previousRole == nullptr || *previousRole != "user" || nextRole == nullptr || *nextRole != "user") {
      messages.push_back(std::move(next));
      return;
    }
    Json content;
    if (previous["content"].is_string() && next["content"].is_string())
      content = previous["content"].get<std::string>() + "\n" + next["content"].get<std::string>();
    else {
      content = userParts(previous["content"]);
      for (const auto &part : userParts(next["content"])) content.push_back(part);
    }
    previous = Json{{"role", "user"}, {"content", std::move(content)}};
  };

  Json pendingAttachments = Json::array();
  std::set<std::string> pendingToolCalls;
  std::vector<Json> pendingSystemUpdates;
  const auto flushAttachments = [&] {
    if (pendingAttachments.empty()) return;
    bridgeTools();
    messages.push_back(Json{{"role", "user"}, {"content", std::exchange(pendingAttachments, Json::array())}});
  };
  const auto flushSystemUpdates = [&] {
    if (pendingSystemUpdates.empty()) return;
    flushAttachments();
    bridgeTools();
    for (auto &update : pendingSystemUpdates) messages.push_back(std::move(update));
    pendingSystemUpdates.clear();
  };

  for (const auto &message : request.messages) {
    const auto messageRole = schema::role(message);
    if (messageRole != "tool" && messageRole != "system") {
      pendingToolCalls.clear();
      flushSystemUpdates();
    }
    if (messageRole == "user") bridgeTools();
    if (messageRole == "system") {
      if (nativeMidTurnSystem) {
        std::vector<schema::TextPart> parts;
        try {
          parts = systemUpdateText("OpenAI Chat", message);
        } catch (const schema::AIError &error) {
          return MessagesOutcome::err(error);
        }
        const bool anyCache = std::any_of(parts.begin(), parts.end(),
                                          [](const schema::TextPart &part) { return part.cache.has_value(); });
        Json lowered;
        if (anyCache && options.cacheControl) {
          Json content = Json::array();
          for (const auto &part : parts) content.push_back(textContent(part.text, options.cacheControl(part.cache)));
          lowered = Json{{"role", "system"}, {"content", std::move(content)}};
        } else {
          std::vector<std::string> texts;
          for (const auto &part : parts) texts.push_back(part.text);
          lowered = Json{{"role", "system"}, {"content", shared::joinText(texts)}};
        }
        if (!pendingToolCalls.empty()) {
          pendingSystemUpdates.push_back(std::move(lowered));
        } else {
          flushAttachments();
          bridgeTools();
          messages.push_back(std::move(lowered));
        }
        continue;
      }
      auto part = shared::wrappedSystemUpdate("OpenAI Chat", message);
      if (!part) return MessagesOutcome::err(part.error());
      const auto cacheControl = options.cacheControl ? options.cacheControl(part.value().cache) : std::nullopt;
      bridgeTools();
      if (!pendingAttachments.empty()) {
        Json content = std::exchange(pendingAttachments, Json::array());
        content.push_back(textContent(part.value().text, cacheControl));
        messages.push_back(Json{{"role", "user"}, {"content", std::move(content)}});
        continue;
      }
      if (!messages.empty()) {
        Json &previous = messages.back();
        const Json *previousRole = member(previous, "role");
        if (previousRole != nullptr && *previousRole == "user" && previous["content"].is_string()) {
          if (cacheControl)
            previous = Json{{"role", "user"},
                            {"content", Json::array({textContent(previous["content"].get<std::string>(), std::nullopt),
                                                      textContent(part.value().text, cacheControl)})}};
          else
            previous = Json{{"role", "user"},
                            {"content", previous["content"].get<std::string>() + "\n" + part.value().text}};
          continue;
        }
        if (previousRole != nullptr && *previousRole == "user" && previous["content"].is_array()) {
          previous["content"].push_back(textContent(part.value().text, cacheControl));
          continue;
        }
      }
      if (cacheControl)
        messages.push_back(
            Json{{"role", "user"}, {"content", Json::array({textContent(part.value().text, cacheControl)})}});
      else
        messages.push_back(Json{{"role", "user"}, {"content", part.value().text}});
      continue;
    }
    if (messageRole == "assistant") {
      const auto &assistant = std::get<schema::AssistantMessage>(message);
      bool onlyReasoningOrBlankText = true;
      for (const auto &part : assistant.content) {
        const bool keep = std::visit(
            [](const auto &item) {
              using Item = std::decay_t<decltype(item)>;
              if constexpr (std::is_same_v<Item, schema::ReasoningPart>)
                return true;
              else if constexpr (std::is_same_v<Item, schema::TextPart>) {
                const auto first = item.text.find_first_not_of(" \t\n\r");
                return first == std::string::npos;
              } else
                return false;
            },
            part);
        onlyReasoningOrBlankText = onlyReasoningOrBlankText && keep;
      }
      if (onlyReasoningOrBlankText) continue;
    }
    if (messageRole == "tool") {
      auto lowered = lowerToolMessages(std::get<schema::ToolMessage>(message), options);
      if (!lowered) return MessagesOutcome::err(lowered.error());
      for (auto &entry : lowered.value().messages) messages.push_back(std::move(entry));
      for (auto &entry : lowered.value().attachments) pendingAttachments.push_back(std::move(entry));
      for (const auto &part : std::get<schema::ToolMessage>(message).content) pendingToolCalls.erase(part.id);
      if (pendingToolCalls.empty()) flushSystemUpdates();
      continue;
    }
    flushAttachments();
    if (messageRole == "assistant") {
      for (const auto &part : std::get<schema::AssistantMessage>(message).content)
        if (const auto *call = std::get_if<schema::ToolCallPart>(&part)) pendingToolCalls.insert(call->id);
    }
    auto lowered = lowerMessage(message, reasoningFieldName, requireReasoning, options);
    if (!lowered) return MessagesOutcome::err(lowered.error());
    pushUser(std::move(lowered).value());
  }
  flushSystemUpdates();
  flushAttachments();
  return MessagesOutcome::ok(Json(std::move(messages)));
}

// --- request options --------------------------------------------------------

bool hasToolHistory(const std::vector<schema::Message> &messages) {
  for (const auto &message : messages) {
    if (schema::role(message) == "tool") return true;
    if (const auto *assistant = std::get_if<schema::AssistantMessage>(&message)) {
      for (const auto &part : assistant->content)
        if (std::holds_alternative<schema::ToolCallPart>(part)) return true;
    }
  }
  return false;
}

std::string lowercase(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::string detectMaxTokensField(const std::string &provider, const std::string &baseURL) {
  const std::string p = lowercase(provider);
  const std::string url = lowercase(baseURL);
  const bool legacy =
      p == "deepseek" || url.find("deepseek.com") != std::string::npos || p == "moonshotai" ||
      url.find("api.moonshot.ai") != std::string::npos || p == "togetherai" ||
      url.find("api.together.") != std::string::npos || p == "zai" || p == "zai-coding-plan" || p == "zhipuai" ||
      p == "zhipuai-coding-plan" || url.find("api.z.ai") != std::string::npos ||
      url.find("open.bigmodel.cn") != std::string::npos || p == "nvidia" ||
      url.find("integrate.api.nvidia.com") != std::string::npos || p == "cerebras" ||
      url.find("cerebras.ai") != std::string::npos || url.find("llm.chutes.ai") != std::string::npos ||
      p == "chutes" || p == "cloudflare-ai-gateway" ||
      url.find("gateway.ai.cloudflare.com") != std::string::npos || p == "cloudflare-workers-ai" ||
      url.find("api.cloudflare.com") != std::string::npos;
  return legacy ? "max_tokens" : "max_completion_tokens";
}

bool detectSupportsStore(const std::string &provider, const std::string &baseURL) {
  const std::string p = lowercase(provider);
  const std::string url = lowercase(baseURL);
  return p == "openai" || p == "azure" || url.find("api.openai.com") != std::string::npos ||
         url.find(".openai.azure.com") != std::string::npos ||
         url.find(".cognitiveservices.azure.com") != std::string::npos ||
         url.find(".services.ai.azure.com") != std::string::npos;
}

bool detectSupportsStrictMode(const std::string &provider, const std::string &baseURL) {
  const std::string p = lowercase(provider);
  const std::string url = lowercase(baseURL);
  const bool moonshot = p == "moonshotai" || p == "moonshotai-cn" || url.find("api.moonshot.") != std::string::npos;
  const bool together = p == "togetherai" || p == "together" || url.find("api.together.") != std::string::npos;
  const bool cloudflare = p == "cloudflare-ai-gateway" || url.find("gateway.ai.cloudflare.com") != std::string::npos;
  const bool nvidia = p == "nvidia" || url.find("integrate.api.nvidia.com") != std::string::npos;
  return !moonshot && !together && !cloudflare && !nvidia;
}

bool detectZaiToolStream(const std::string &provider, const std::string &baseURL, const std::string &modelID) {
  const std::string p = lowercase(provider);
  const std::string url = lowercase(baseURL);
  const bool zai = p == "zai" || p == "zai-coding-plan" || p == "zhipuai" || p == "zhipuai-coding-plan" ||
                   url.find("api.z.ai") != std::string::npos || url.find("open.bigmodel.cn") != std::string::npos;
  if (!zai) return false;
  const std::string id = lowercase(modelID);
  if (id == "glm-4.5" || id == "glm-4.5-air" || id == "glm-4.5-flash" || id == "glm-4.5v") return false;
  return true;
}

std::optional<bool> resolveParallelToolCalls(const route::Request &request,
                                            const utils::open_responses_options::Options &options) {
  if (options.parallelToolCalls) return options.parallelToolCalls;
  if (request.toolChoice && request.toolChoice->disableParallelToolUse)
    return !*request.toolChoice->disableParallelToolUse;
  return std::nullopt;
}

Json lowerOptions(const route::Request &request, bool supportsStore, bool hasActiveTools) {
  const auto options = utils::open_responses_options::resolve(request);
  const auto parallelToolCalls = hasActiveTools ? resolveParallelToolCalls(request, options) : std::nullopt;
  // Default off: strict providers 400 on unknown body fields, so only send the
  // key where compatibility explicitly allows it.
  std::optional<std::string> cacheKey;
  if (shared::acceptsAffinity(request.model).value_or(false)) cacheKey = shared::promptCacheKey(request);

  Json out = Json::object();
  if (supportsStore) out["store"] = options.store.value_or(false);
  if (cacheKey) out["prompt_cache_key"] = *cacheKey;
  if (!cache_policy::placesMarkers(request)) {
    const Json ttl = utils::cache::openAIRequestTTL(cache_policy::requestTTL(request));
    for (const auto &[key, value] : ttl.items()) out[key] = value;
  }
  if (options.reasoningEffort) out["reasoning_effort"] = *options.reasoningEffort;
  if (options.textVerbosity) out["verbosity"] = *options.textVerbosity;
  if (options.serviceTier) out["service_tier"] = *options.serviceTier;
  if (parallelToolCalls) out["parallel_tool_calls"] = *parallelToolCalls;
  if (options.metadata) out["metadata"] = *options.metadata;
  if (options.safetyIdentifier) out["safety_identifier"] = *options.safetyIdentifier;
  return out;
}

std::function<std::optional<CacheControl>(const std::optional<schema::CacheHint> &)> declaredCacheControl(
    const route::Request &request) {
  if (!cache_policy::explicitCache(request)) return {};
  auto budget = std::make_shared<utils::cache::CacheControlBudget>();
  return [budget](const std::optional<schema::CacheHint> &hint) { return (*budget)(hint); };
}

}  // namespace

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request,
                                                                    LoweringOptions options) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const auto compatibility = request.model.language ? request.model.language->compatibility : std::nullopt;
  const auto capabilities = request.model.language ? request.model.language->capabilities : std::nullopt;
  if (compatibility && compatibility->reasoningField &&
      RESERVED_REASONING_FIELDS.count(*compatibility->reasoningField) != 0) {
    co_return Outcome::err(shared::invalidRequest("OpenAI Chat reasoning field conflicts with reserved field " +
                                                  *compatibility->reasoningField));
  }

  const auto definitions = lazycode::ai::flattenTools(request.tools);
  const std::string provider = request.model.provider;
  std::string baseURL;
  if (request.model.language && request.model.language->api.host.baseURL)
    if (const auto *fixed = std::get_if<std::string>(&*request.model.language->api.host.baseURL)) baseURL = *fixed;

  const std::string detectedMaxTokensField = detectMaxTokensField(provider, baseURL);
  std::string maxTokensField = detectedMaxTokensField;
  if (compatibility && compatibility->maxTokensField)
    maxTokensField = std::string(lazycode::schema::model_compatibility::toString(*compatibility->maxTokensField));
  const bool supportsStore = capabilities && capabilities->store ? *capabilities->store
                                                                 : detectSupportsStore(provider, baseURL);
  const bool supportsStrictMode =
      capabilities && capabilities->tools && capabilities->tools->strict
          ? *capabilities->tools->strict
          : detectSupportsStrictMode(provider, baseURL);
  const bool zaiToolStream = compatibility && compatibility->zaiToolStream
                                 ? *compatibility->zaiToolStream
                                 : detectZaiToolStream(provider, baseURL, request.model.id);
  const bool hasHistory = hasToolHistory(request.messages);
  const bool hasActiveTools = !definitions.empty();
  const auto custom = openai_freeform::tools(request);

  MessageLoweringOptions lowering;
  static_cast<LoweringOptions &>(lowering) = std::move(options);
  lowering.custom = custom;
  if (!lowering.cacheControl) lowering.cacheControl = declaredCacheControl(request);

  auto messages = lowerMessages(request, lowering);
  if (!messages) co_return Outcome::err(messages.error());

  Json tools = Json();
  if (definitions.empty()) {
    if (hasHistory) tools = Json::array();
  } else {
    tools = Json::array();
    for (const auto &tool : definitions) {
      const auto found = custom.find(tool.name);
      tools.push_back(lowerTool(tool, lowering, supportsStrictMode,
                                found == custom.end() ? std::nullopt : std::optional<openai_freeform::Custom>(found->second)));
    }
  }

  Json body = Json::object();
  body["model"] = request.model.id;
  body["messages"] = std::move(messages).value();
  if (!tools.is_null()) body["tools"] = std::move(tools);
  if (hasActiveTools && request.toolChoice) body["tool_choice"] = lowerToolChoice(*request.toolChoice, custom);
  body["stream"] = true;
  if (!capabilities || !capabilities->streamUsage || *capabilities->streamUsage)
    body["stream_options"] = Json{{"include_usage", true}};
  if (zaiToolStream && hasActiveTools) body["tool_stream"] = true;
  if (maxTokensField == "max_completion_tokens")
    body["max_completion_tokens"] = request.maxTokens;
  else
    body["max_tokens"] = request.maxTokens;
  const auto put = [&](const char *key, const auto &value) {
    if (value) body[key] = *value;
  };
  put("temperature", request.temperature);
  put("top_p", request.topP);
  put("frequency_penalty", request.frequencyPenalty);
  put("presence_penalty", request.presencePenalty);
  put("seed", request.seed);
  put("stop", request.stop);
  const Json optionFields = lowerOptions(request, supportsStore, hasActiveTools);
  for (const auto &[key, value] : optionFields.items()) body[key] = value;
  co_return Outcome::ok(std::move(body));
}

route::LanguageProtocol protocol() {
  route::LanguageProtocol out;
  out.id = "openai-chat";
  out.nativeKeys = nativeKeys;
  out.body.from = [](const route::Request &request) { return fromRequest(request); };
  out.stream.event = [](const std::string &frame) { return decodeEvent(frame); };
  return route::protocol::make(out);
}

api::LanguageApi api() {
  route::HttpInput input;
  input.name = "openai-chat";
  input.protocol = protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(std::string(PATH));
  input.framing = route::framing::sse;
  auto out = route::http(std::move(input));
  out.host.baseURL = api::BaseURL(std::string(DEFAULT_BASE_URL));
  return out;
}



// --- stream helpers ---------------------------------------------------------

namespace {

std::optional<double> firstOf(const std::vector<std::optional<double>> &values) {
  for (const auto &value : values)
    if (value) return value;
  return std::nullopt;
}

std::optional<double> numberAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_number()) return std::nullopt;
  return value->get<double>();
}

std::optional<double> detailAt(const Json &object, const char *key, const char *name) {
  const Json *details = member(object, key);
  if (details == nullptr || !details->is_object()) return std::nullopt;
  return numberAt(*details, name);
}

}  // namespace

lazycode::Result<schema::FinishReason, schema::AIError> mapFinishReason(const Json &event,
                                                                       const std::string &reason) {
  using ReasonOutcome = lazycode::Result<schema::FinishReason, schema::AIError>;
  if (reason == "error" || reason == "network_error") {
    const std::string body = lazycode::ai::utils::json::encodeJson(event);
    schema::Provider failure;
    failure.message = reason == "error" ? "Provider reported an error (finish_reason: error)"
                                       : "Provider reported a network error (finish_reason: network_error)";
    failure.body = body;
    failure.code = lazycode::ai::utils::provider_codes::reportedCode(std::optional<std::string>(body), std::nullopt);
    failure.problem = reason == "error" ? schema::ProviderProblem::unknown : schema::ProviderProblem::internal;
    return ReasonOutcome::err(schema::AIError{failure, std::nullopt});
  }
  if (reason == "stop" || reason == "end") return ReasonOutcome::ok(schema::FinishReason::stop);
  // Z.AI stops with model_context_window_exceeded when the prompt plus output fill the context window.
  if (reason == "length" || reason == "model_context_window_exceeded")
    return ReasonOutcome::ok(schema::FinishReason::length);
  // Z.AI ends a response its safety review blocked with "sensitive".
  if (reason == "content_filter" || reason == "sensitive")
    return ReasonOutcome::ok(schema::FinishReason::content_filter);
  if (reason == "function_call" || reason == "tool_calls")
    return ReasonOutcome::ok(schema::FinishReason::tool_calls);
  return ReasonOutcome::ok(schema::FinishReason::unknown);
}

std::optional<schema::Usage> mapUsage(const Json *usage, const std::string &metadataKey, const Json &frame) {
  if (usage == nullptr || !usage->is_object()) return std::nullopt;
  // OpenAI reports prompt_tokens (inclusive) with cached-read and cache-write
  // subsets, and completion_tokens (inclusive) with a reasoning subset.
  const auto input = numberAt(*usage, "prompt_tokens");
  const auto completion = numberAt(*usage, "completion_tokens");
  const auto cached = firstOf({detailAt(*usage, "prompt_tokens_details", "cached_tokens"),
                               numberAt(*usage, "prompt_cache_hit_tokens"), numberAt(*usage, "cached_tokens"),
                               numberAt(*usage, "cache_read_input_tokens")});
  const auto cacheWrite = firstOf({detailAt(*usage, "prompt_tokens_details", "cache_write_tokens"),
                                   numberAt(*usage, "cache_created_input_tokens")});
  const auto reasoning = firstOf({detailAt(*usage, "completion_tokens_details", "reasoning_tokens"),
                                  numberAt(*usage, "reasoning_tokens")});
  const auto total = numberAt(*usage, "total_tokens");
  // Copilot's Gemini counts reasoning beside completion_tokens rather than inside it; the total tells which.
  std::optional<double> output = completion;
  if (completion && reasoning && total == shared::sumTokens({input, completion, reasoning}))
    output = *completion + *reasoning;
  schema::Usage out;
  out.inputTokens = input;
  out.outputTokens = output;
  out.nonCachedInputTokens = shared::subtractTokens(input, shared::sumTokens({cached, cacheWrite}));
  out.cacheReadInputTokens = cached;
  out.cacheWriteInputTokens = cacheWrite;
  out.reasoningTokens = reasoning;
  out.totalTokens = shared::totalTokens(input, output, total);
  if (const auto billing = shared::reportedBilling(*usage, {frame})) out.cost = billing;
  out.native = Json{{metadataKey, *usage}};
  return out;
}

// --- the stream event -------------------------------------------------------

namespace {

bool isNullableString(const Json *value) { return value == nullptr || value->is_null() || value->is_string(); }

bool isNullableNumber(const Json *value) { return value == nullptr || value->is_null() || value->is_number(); }

bool validUsage(const Json &usage) {
  if (!usage.is_object()) return false;
  for (const auto &[key, value] : usage.items()) {
    if (key == "prompt_tokens_details" || key == "completion_tokens_details") {
      if (!value.is_null() && !value.is_object()) return false;
      continue;
    }
    if (!value.is_null() && !value.is_number()) return false;
  }
  return true;
}

bool validToolCallDelta(const Json &call) {
  if (!call.is_object()) return false;
  if (!isNullableNumber(member(call, "index"))) return false;
  if (!isNullableString(member(call, "id"))) return false;
  if (const Json *function = member(call, "function"); function != nullptr && !function->is_null()) {
    if (!function->is_object()) return false;
    if (!isNullableString(member(*function, "name")) || !isNullableString(member(*function, "arguments")))
      return false;
  }
  if (const Json *custom = member(call, "custom"); custom != nullptr && !custom->is_null()) {
    if (!custom->is_object()) return false;
    if (!isNullableString(member(*custom, "name")) || !isNullableString(member(*custom, "input"))) return false;
  }
  return true;
}

bool validDelta(const Json &delta) {
  if (!delta.is_object()) return false;
  for (const auto *key : {"content", "refusal", "reasoning_content", "reasoning", "reasoning_text", "reasoning_opaque"})
    if (!isNullableString(member(delta, key))) return false;
  if (const Json *calls = member(delta, "tool_calls"); calls != nullptr && !calls->is_null()) {
    if (!calls->is_array()) return false;
    for (const auto &call : *calls)
      if (!validToolCallDelta(call)) return false;
  }
  return true;
}

bool validChoice(const Json &choice) {
  if (!choice.is_object()) return false;
  if (const Json *delta = member(choice, "delta"); delta != nullptr && !delta->is_null() && !validDelta(*delta))
    return false;
  if (!isNullableString(member(choice, "finish_reason")) || !isNullableString(member(choice, "native_finish_reason")))
    return false;
  if (const Json *usage = member(choice, "usage"); usage != nullptr && !usage->is_null() && !validUsage(*usage))
    return false;
  return true;
}

bool validEvent(const Json &event) {
  if (!event.is_object()) return false;
  if (const Json *choices = member(event, "choices"); choices != nullptr && !choices->is_null()) {
    if (!choices->is_array()) return false;
    for (const auto &choice : *choices)
      if (!validChoice(choice)) return false;
  }
  if (const Json *usage = member(event, "usage"); usage != nullptr && !usage->is_null() && !validUsage(*usage))
    return false;
  if (const Json *error = member(event, "error"); error != nullptr && !error->is_null()) {
    if (!error->is_object()) return false;
    const Json *message = member(*error, "message");
    if (message == nullptr || !message->is_string()) return false;
    const Json *code = member(*error, "code");
    if (code != nullptr && !code->is_null() && !code->is_string() && !code->is_number()) return false;
  }
  return true;
}

}  // namespace

lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame) {
  using EventOutcome = lazycode::Result<Json, schema::AIError>;
  if (frame == "[DONE]") return EventOutcome::ok(Json("[DONE]"));
  auto parsed = shared::parseJson("openai-chat", frame, "Invalid JSON");
  if (!parsed) return EventOutcome::err(parsed.error());
  if (!validEvent(parsed.value()))
    return EventOutcome::err(shared::eventError("openai-chat", "Invalid event", frame));
  return EventOutcome::ok(std::move(parsed).value());
}

}  // namespace lazycode::ai::protocols::openai_chat
