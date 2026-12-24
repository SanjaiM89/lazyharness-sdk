#include "ai/schema/messages.hpp"

#include <stdexcept>
#include <typeinfo>
#include <typeindex>
#include <type_traits>
#include <utility>

namespace lazycode::ai::schema {

namespace {

using lazycode::schema::ObjectDecoder;
using lazycode::schema::decodeValue;
using lazycode::schema::encodeValue;
using lazycode::schema::put;

bool isArray(const Json &value) { return value.is_array(); }

// Moves the deprecated `providerMetadata` to `native`, which wins when both
// are given.
Json withNative(Json input) {
  if (!input.is_object() || !input.contains("providerMetadata")) return input;
  if (!input.contains("native")) input["native"] = input["providerMetadata"];
  input.erase("providerMetadata");
  return input;
}

// Content input: a string is one text part, a single part becomes an array.
Json contentArray(const Json &input) {
  if (input.is_string()) return Json::array({Json{{"type", "text"}, {"text", input}}});
  if (isArray(input)) return input;
  return Json::array({input});
}

Json normalizeMediaPart(const Json &part) {
  Json out = withNative(part);
  if (!out.is_object() || !out.contains("type") || out["type"] != "media" || !out.contains("media")) return out;
  const std::optional<std::string> mediaType =
      out.contains("mediaType") && out["mediaType"].is_string()
          ? std::optional<std::string>(out["mediaType"].get<std::string>())
          : std::nullopt;
  const Json &raw = out["media"];
  // An Asset encoded as `{source: ...}` passes through Media.make unchanged.
  if (raw.is_object() && raw.contains("source")) {
    out.erase("mediaType");
    return out;
  }
  std::optional<media::Input> input;
  if (raw.is_string()) {
    input = raw.get<std::string>();
  } else if (raw.is_array()) {
    std::vector<uint8_t> bytes;
    for (const auto &item : raw) bytes.push_back(static_cast<uint8_t>(item.get<int>()));
    input = std::move(bytes);
  } else if (raw.is_object()) {
    input = decodeValue<media::Asset>(raw);
  } else {
    return out;
  }
  auto made = media::make(*input, mediaType);
  if (!made) throw std::runtime_error("invalid media part: " + made.error().message());
  out["media"] = encodeValue(*made);
  out.erase("mediaType");
  return out;
}

ToolChanges toolChanges(const Json &input) {
  ToolChanges out;
  if (!input.is_object()) return out;
  if (input.contains("add") && input["add"].is_array()) {
    for (const auto &item : input["add"]) {
      Json entry = item;
      if (entry.is_object() && !entry.contains("type")) entry["type"] = "tool";
      out.add.push_back(decodeValue<ToolEntry>(entry));
    }
  }
  if (input.contains("remove") && input["remove"].is_array()) {
    for (const auto &item : input["remove"]) {
      out.remove.push_back(item.is_string() ? item.get<std::string>() : item.value("name", ""));
    }
  }
  return out;
}

Json normalizeToolResultPart(const Json &input) {
  Json part = withNative(input);
  if (!part.is_object()) return part;
  if (!part.contains("type")) part["type"] = "tool-result";
  if (part.contains("result")) {
    const std::optional<std::string> resultType =
        part.contains("resultType") ? std::optional<std::string>(part["resultType"].get<std::string>()) : std::nullopt;
    part["result"] = encodeValue(makeToolResultValue(part["result"], resultType));
    part.erase("resultType");
  }
  return part;
}

Json normalizeContent(const Json &input, std::string_view messageRole) {
  Json array = contentArray(input);
  Json out = Json::array();
  for (const auto &item : array) {
    if (messageRole == "tool") {
      out.push_back(normalizeToolResultPart(item));
      continue;
    }
    Json part = item;
    if (part.is_string()) part = Json{{"type", "text"}, {"text", part}};
    if (messageRole == "user" || messageRole == "assistant") part = normalizeMediaPart(part);
    else part = withNative(part);
    out.push_back(part);
  }
  return out;
}

}  // namespace

std::string_view role(const Message &message) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, SystemMessage>) return "system";
        else if constexpr (std::is_same_v<T, UserMessage>) return "user";
        else if constexpr (std::is_same_v<T, AssistantMessage>) return "assistant";
        else return "tool";
      },
      message);
}

TextPart textPart(std::string text, std::optional<CacheHint> cache, std::optional<NativeMetadata> native) {
  return TextPart{std::move(text), std::move(cache), std::move(native)};
}

ReasoningPart reasoningPart(std::string text, std::optional<std::string> encrypted, std::optional<CacheHint> cache,
                            std::optional<NativeMetadata> native) {
  return ReasoningPart{std::move(text), std::move(encrypted), std::move(cache), std::move(native)};
}

EffortPart effortPart(std::optional<ReasoningEffort> effort, std::optional<ReasoningEffort> previous) {
  return EffortPart{std::move(effort), std::move(previous)};
}

namespace content_part {
namespace {
bool matches(const Json &value, const std::type_info &want) {
  const auto decoded = lazycode::schema::decode<ContentPart>(value);
  if (!decoded) return false;
  return std::visit(
      [&](const auto &part) { return std::type_index(typeid(part)) == std::type_index(want); }, decoded.value());
}
}  // namespace
bool text(const Json &value) { return matches(value, typeid(TextPart)); }
bool media(const Json &value) { return matches(value, typeid(MediaPart)); }
bool toolCall(const Json &value) { return matches(value, typeid(ToolCallPart)); }
bool toolResult(const Json &value) { return matches(value, typeid(ToolResultPart)); }
bool reasoning(const Json &value) { return matches(value, typeid(ReasoningPart)); }
bool compaction(const Json &value) { return matches(value, typeid(CompactionPart)); }
bool effort(const Json &value) { return matches(value, typeid(EffortPart)); }
}  // namespace content_part

Message makeMessage(const Json &input) {
  Json normalized = input;
  if (!normalized.is_object()) throw std::runtime_error("A message must be an object");
  const std::string messageRole = normalized.value("role", "");
  if (normalized.contains("content")) normalized["content"] = normalizeContent(normalized["content"], messageRole);
  if (messageRole == "system" && normalized.contains("tools")) normalized["tools"] = encodeValue(toolChanges(normalized["tools"]));
  if (messageRole == "user" || messageRole == "assistant") normalized = ::lazycode::ai::schema::withNative(normalized);
  return decodeValue<Message>(normalized);
}

Message makeSystem(const Json &content, std::optional<std::string> id, std::optional<ToolChanges> tools) {
  Json input = Json{{"role", "system"}, {"content", content}};
  if (id) input["id"] = *id;
  if (tools) input["tools"] = encodeValue(*tools);
  return makeMessage(input);
}

Message makeUser(const Json &content, std::optional<std::string> id) {
  Json input = Json{{"role", "user"}, {"content", content}};
  if (id) input["id"] = *id;
  return makeMessage(input);
}

Message makeAssistant(const Json &content, std::optional<std::string> id) {
  Json input = Json{{"role", "assistant"}, {"content", content}};
  if (id) input["id"] = *id;
  return makeMessage(input);
}

Message makeTool(const std::vector<ToolResultPart> &results, std::optional<std::string> id) {
  ToolMessage message;
  message.id = std::move(id);
  message.content = results;
  return message;
}

Message system(const Json &content) { return makeSystem(content); }
Message user(const Json &content) { return makeUser(content); }
Message assistant(const Json &content) { return makeAssistant(content); }

Message effort(const std::optional<ReasoningEffort> &effort, const std::optional<ReasoningEffort> &previous) {
  return makeSystem(Json::array({encodeValue(EffortPart{effort, previous})}));
}

Message tools(const ToolChanges &changes) {
  SystemMessage message;
  message.tools = changes;
  return message;
}

Message tool(const std::vector<ToolResultPart> &results) { return makeTool(results); }

std::string text(const Message &message) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        std::string out;
        for (const auto &part : item.content) {
          if constexpr (std::is_same_v<T, ToolMessage>) {
            (void)part;
          } else {
            std::visit(
                [&](const auto &inner) {
                  using I = std::decay_t<decltype(inner)>;
                  if constexpr (std::is_same_v<I, TextPart>) out += inner.text;
                },
                part);
          }
        }
        return out;
      },
      message);
}

std::string reasoning(const AssistantMessage &message) {
  std::string out;
  for (const auto &part : message.content) {
    if (const auto *value = std::get_if<ReasoningPart>(&part)) out += value->text;
  }
  return out;
}

std::vector<ToolCallPart> toolCalls(const AssistantMessage &message) {
  std::vector<ToolCallPart> out;
  for (const auto &part : message.content) {
    if (const auto *value = std::get_if<ToolCallPart>(&part)) out.push_back(*value);
  }
  return out;
}

}  // namespace lazycode::ai::schema


namespace lazycode::schema {

namespace msg = lazycode::ai::schema;

msg::SystemPart Codec<msg::SystemPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "text") fields.fail("type", "expected text");
  msg::SystemPart out;
  out.text = fields.required<std::string>("text");
  out.cache = fields.optional<msg::CacheHint>("cache");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<msg::SystemPart>::encode(const msg::SystemPart &value) {
  Json out = Json::object();
  out["type"] = "text";
  put(out, "text", value.text);
  put(out, "cache", value.cache);
  put(out, "metadata", value.metadata);
  return out;
}

msg::TextPart Codec<msg::TextPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "text") fields.fail("type", "expected text");
  msg::TextPart out;
  out.text = fields.required<std::string>("text");
  out.cache = fields.optional<msg::CacheHint>("cache");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::TextPart>::encode(const msg::TextPart &value) {
  Json out = Json::object();
  out["type"] = "text";
  put(out, "text", value.text);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  return out;
}

msg::MediaPart Codec<msg::MediaPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "media") fields.fail("type", "expected media");
  auto media = fields.required<lazycode::ai::media::Asset>("media");
  auto filename = fields.optional<std::string>("filename");
  auto cache = fields.optional<msg::CacheHint>("cache");
  auto native = fields.optional<msg::NativeMetadata>("native");
  return msg::MediaPart{std::move(media), std::move(filename), std::move(cache), std::move(native)};
}

Json Codec<msg::MediaPart>::encode(const msg::MediaPart &value) {
  Json out = Json::object();
  out["type"] = "media";
  out["media"] = encodeValue(value.media);
  put(out, "filename", value.filename);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  return out;
}

msg::ToolCallPart Codec<msg::ToolCallPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "tool-call") fields.fail("type", "expected tool-call");
  msg::ToolCallPart out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.nameSpace = fields.optional<std::string>("namespace");
  out.input = fields.required<Json>("input");
  out.providerExecuted = fields.optional<bool>("providerExecuted");
  out.cache = fields.optional<msg::CacheHint>("cache");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::ToolCallPart>::encode(const msg::ToolCallPart &value) {
  Json out = Json::object();
  out["type"] = "tool-call";
  put(out, "id", value.id);
  put(out, "name", value.name);
  put(out, "namespace", value.nameSpace);
  put(out, "input", value.input);
  put(out, "providerExecuted", value.providerExecuted);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  return out;
}

msg::ToolResultPart Codec<msg::ToolResultPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "tool-result") fields.fail("type", "expected tool-result");
  msg::ToolResultPart out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.nameSpace = fields.optional<std::string>("namespace");
  out.result = fields.required<msg::ToolResultValue>("result");
  const auto running = fields.optional<bool>("running");
  if (running && !*running) fields.fail("running", "expected true");
  out.running = running.has_value();
  out.providerExecuted = fields.optional<bool>("providerExecuted");
  out.cache = fields.optional<msg::CacheHint>("cache");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::ToolResultPart>::encode(const msg::ToolResultPart &value) {
  Json out = Json::object();
  out["type"] = "tool-result";
  put(out, "id", value.id);
  put(out, "name", value.name);
  put(out, "namespace", value.nameSpace);
  put(out, "result", value.result);
  if (value.running) out["running"] = true;
  put(out, "providerExecuted", value.providerExecuted);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  return out;
}

msg::ReasoningPart Codec<msg::ReasoningPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "reasoning") fields.fail("type", "expected reasoning");
  msg::ReasoningPart out;
  out.text = fields.required<std::string>("text");
  out.encrypted = fields.optional<std::string>("encrypted");
  out.cache = fields.optional<msg::CacheHint>("cache");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::ReasoningPart>::encode(const msg::ReasoningPart &value) {
  Json out = Json::object();
  out["type"] = "reasoning";
  put(out, "text", value.text);
  put(out, "encrypted", value.encrypted);
  put(out, "cache", value.cache);
  put(out, "native", value.native);
  return out;
}

msg::CompactionPart Codec<msg::CompactionPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "compaction") fields.fail("type", "expected compaction");
  const auto provider = fields.required<std::string>("provider");
  const auto id = fields.optional<std::string>("id");
  if (fields.has("encrypted")) {
    if (fields.has("text")) fields.fail("text", "an encrypted compaction has no text");
    return msg::EncryptedCompactionPart{provider, id, fields.required<std::string>("encrypted")};
  }
  return msg::SummaryCompactionPart{provider, id, fields.nullable<std::string>("text")};
}

Json Codec<msg::CompactionPart>::encode(const msg::CompactionPart &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        out["type"] = "compaction";
        put(out, "provider", item.provider);
        put(out, "id", item.id);
        if constexpr (std::is_same_v<T, msg::EncryptedCompactionPart>) {
          put(out, "encrypted", item.encrypted);
        } else if (item.text) {
          put(out, "text", *item.text);
        } else {
          out["text"] = nullptr;
        }
        return out;
      },
      value);
}

msg::EffortPart Codec<msg::EffortPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "effort") fields.fail("type", "expected effort");
  msg::EffortPart out;
  out.effort = fields.optional<std::string>("effort");
  out.previous = fields.optional<std::string>("previous");
  return out;
}

Json Codec<msg::EffortPart>::encode(const msg::EffortPart &value) {
  Json out = Json::object();
  out["type"] = "effort";
  put(out, "effort", value.effort);
  put(out, "previous", value.previous);
  return out;
}

msg::ContentPart Codec<msg::ContentPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") return decodeValue<msg::TextPart>(value);
  if (type == "media") return decodeValue<msg::MediaPart>(value);
  if (type == "tool-call") return decodeValue<msg::ToolCallPart>(value);
  if (type == "tool-result") return decodeValue<msg::ToolResultPart>(value);
  if (type == "reasoning") return decodeValue<msg::ReasoningPart>(value);
  if (type == "compaction") return decodeValue<msg::CompactionPart>(value);
  if (type == "effort") return decodeValue<msg::EffortPart>(value);
  fields.fail("type", "unknown content part type");
}

Json Codec<msg::ContentPart>::encode(const msg::ContentPart &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

msg::ToolChanges Codec<msg::ToolChanges>::decode(const Json &value) {
  ObjectDecoder fields(value);
  msg::ToolChanges out;
  out.add = fields.required<std::vector<msg::ToolEntry>>("add");
  out.remove = fields.required<std::vector<std::string>>("remove");
  return out;
}

Json Codec<msg::ToolChanges>::encode(const msg::ToolChanges &value) {
  Json out = Json::object();
  put(out, "add", value.add);
  put(out, "remove", value.remove);
  return out;
}

msg::SystemMessage Codec<msg::SystemMessage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("role") != "system") fields.fail("role", "expected system");
  msg::SystemMessage out;
  out.id = fields.optional<std::string>("id");
  out.content = fields.required<std::vector<std::variant<msg::TextPart, msg::EffortPart>>>("content");
  out.tools = fields.optional<msg::ToolChanges>("tools");
  return out;
}

Json Codec<msg::SystemMessage>::encode(const msg::SystemMessage &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["role"] = "system";
  put(out, "content", value.content);
  put(out, "tools", value.tools);
  return out;
}

msg::UserMessage Codec<msg::UserMessage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("role") != "user") fields.fail("role", "expected user");
  msg::UserMessage out;
  out.id = fields.optional<std::string>("id");
  out.content = fields.required<std::vector<std::variant<msg::TextPart, msg::MediaPart>>>("content");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::UserMessage>::encode(const msg::UserMessage &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["role"] = "user";
  put(out, "content", value.content);
  put(out, "native", value.native);
  return out;
}

msg::AssistantMessage Codec<msg::AssistantMessage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("role") != "assistant") fields.fail("role", "expected assistant");
  msg::AssistantMessage out;
  out.id = fields.optional<std::string>("id");
  out.content = fields.required<std::vector<std::variant<msg::TextPart, msg::ReasoningPart, msg::ToolCallPart,
                                                          msg::ToolResultPart, msg::MediaPart,
                                                          msg::CompactionPart>>>("content");
  out.native = fields.optional<msg::NativeMetadata>("native");
  return out;
}

Json Codec<msg::AssistantMessage>::encode(const msg::AssistantMessage &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["role"] = "assistant";
  put(out, "content", value.content);
  put(out, "native", value.native);
  return out;
}

msg::ToolMessage Codec<msg::ToolMessage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("role") != "tool") fields.fail("role", "expected tool");
  msg::ToolMessage out;
  out.id = fields.optional<std::string>("id");
  out.content = fields.required<std::vector<msg::ToolResultPart>>("content");
  return out;
}

Json Codec<msg::ToolMessage>::encode(const msg::ToolMessage &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["role"] = "tool";
  put(out, "content", value.content);
  return out;
}

msg::Message Codec<msg::Message>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string role = fields.required<std::string>("role");
  if (role == "system") return decodeValue<msg::SystemMessage>(value);
  if (role == "user") return decodeValue<msg::UserMessage>(value);
  if (role == "assistant") return decodeValue<msg::AssistantMessage>(value);
  if (role == "tool") return decodeValue<msg::ToolMessage>(value);
  fields.fail("role", "unknown message role");
}

Json Codec<msg::Message>::encode(const msg::Message &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

msg::ToolChoice Codec<msg::ToolChoice>::decode(const Json &value) {
  ObjectDecoder fields(value);
  msg::ToolChoice out;
  out.type = fields.required<std::string>("type");
  if (out.type != "auto" && out.type != "none" && out.type != "required" && out.type != "tool") {
    fields.fail("type", "expected auto, none, required or tool");
  }
  if (out.type == "tool") out.name = fields.required<std::string>("name");
  out.disableParallelToolUse = fields.optional<bool>("disableParallelToolUse");
  return out;
}

Json Codec<msg::ToolChoice>::encode(const msg::ToolChoice &value) {
  Json out = Json::object();
  out["type"] = value.type;
  put(out, "name", value.name);
  put(out, "disableParallelToolUse", value.disableParallelToolUse);
  return out;
}

}  // namespace lazycode::schema
