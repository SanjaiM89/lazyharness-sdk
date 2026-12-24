#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/schema/ids.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::schema {

// `native` under its earlier name, still accepted by constructors and decoders.
struct DeprecatedNative {
  std::optional<NativeMetadata> providerMetadata;
};

// --- content parts ----------------------------------------------------------

struct SystemPart {
  std::string text;
  std::optional<CacheHint> cache;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const SystemPart &) const = default;
};

struct TextPart {
  std::string text;
  std::optional<CacheHint> cache;
  std::optional<NativeMetadata> native;

  bool operator==(const TextPart &) const = default;
};

struct MediaPart {
  media::Asset media;
  std::optional<std::string> filename;
  std::optional<CacheHint> cache;
  std::optional<NativeMetadata> native;

  bool operator==(const MediaPart &) const = default;
};

struct ToolCallPart {
  std::string id;
  std::string name;
  std::optional<std::string> nameSpace;
  Json input;
  std::optional<bool> providerExecuted;
  std::optional<CacheHint> cache;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolCallPart &) const = default;
};

struct ToolResultPart {
  std::string id;
  std::string name;
  std::optional<std::string> nameSpace;
  ToolResultValue result;
  // Not the final result: the call is still running, and a later tool message
  // carries its final result.
  bool running = false;
  std::optional<bool> providerExecuted;
  std::optional<CacheHint> cache;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolResultPart &) const = default;
};

struct ReasoningPart {
  std::string text;
  std::optional<std::string> encrypted;
  std::optional<CacheHint> cache;
  std::optional<NativeMetadata> native;

  bool operator==(const ReasoningPart &) const = default;
};

// A provider's opaque context checkpoint.
struct EncryptedCompactionPart {
  ProviderID provider;
  std::optional<std::string> id;
  std::string encrypted;

  bool operator==(const EncryptedCompactionPart &) const = default;
};

// A provider-generated summary; null text means the provider failed to
// produce one, so prior history must be retained.
struct SummaryCompactionPart {
  ProviderID provider;
  std::optional<std::string> id;
  std::optional<std::string> text;

  bool operator==(const SummaryCompactionPart &) const = default;
};

using CompactionPart = std::variant<EncryptedCompactionPart, SummaryCompactionPart>;

// Reasoning effort changed here, from `previous` to `effort`.
struct EffortPart {
  std::optional<ReasoningEffort> effort;
  std::optional<ReasoningEffort> previous;

  bool operator==(const EffortPart &) const = default;
};

using ContentPart =
    std::variant<TextPart, MediaPart, ToolCallPart, ToolResultPart, ReasoningPart, CompactionPart, EffortPart>;

// Tagged-union guards: each reports whether a raw content part decodes to
// that variant, mirroring the schema's generated guards.
namespace content_part {
bool text(const Json &value);
bool media(const Json &value);
bool toolCall(const Json &value);
bool toolResult(const Json &value);
bool reasoning(const Json &value);
bool compaction(const Json &value);
bool effort(const Json &value);
}  // namespace content_part

// Tools changed here: `add` appends or redefines tools by name, `remove`
// drops them by name.
struct ToolChanges {
  std::vector<ToolEntry> add;
  std::vector<std::string> remove;

  bool operator==(const ToolChanges &) const = default;
};

// --- messages ---------------------------------------------------------------

struct SystemMessage {
  std::optional<std::string> id;
  std::vector<std::variant<TextPart, EffortPart>> content;
  std::optional<ToolChanges> tools;

  bool operator==(const SystemMessage &) const = default;
};

struct UserMessage {
  std::optional<std::string> id;
  std::vector<std::variant<TextPart, MediaPart>> content;
  std::optional<NativeMetadata> native;

  bool operator==(const UserMessage &) const = default;
};

// The parts an assistant message may carry.
using AssistantPart =
    std::variant<TextPart, ReasoningPart, ToolCallPart, ToolResultPart, MediaPart, CompactionPart>;

struct AssistantMessage {
  std::optional<std::string> id;
  std::vector<AssistantPart> content;
  std::optional<NativeMetadata> native;

  bool operator==(const AssistantMessage &) const = default;
};

struct ToolMessage {
  std::optional<std::string> id;
  std::vector<ToolResultPart> content;

  bool operator==(const ToolMessage &) const = default;
};

using Message = std::variant<SystemMessage, UserMessage, AssistantMessage, ToolMessage>;

// The `role` of a message.
std::string_view role(const Message &message);

// Loose constructor input, normalized like upstream's Message.make: content may
// be a string, one part or an array of parts, and `providerMetadata` becomes
// `native`.
Message makeMessage(const Json &input);

Message makeSystem(const Json &content, std::optional<std::string> id = std::nullopt,
                   std::optional<ToolChanges> tools = std::nullopt);
Message makeUser(const Json &content, std::optional<std::string> id = std::nullopt);
Message makeAssistant(const Json &content, std::optional<std::string> id = std::nullopt);
Message makeTool(const std::vector<ToolResultPart> &results, std::optional<std::string> id = std::nullopt);

// An operator-authored instruction at this chronological point.
Message system(const Json &content);
Message user(const Json &content);
Message assistant(const Json &content);
Message effort(const std::optional<ReasoningEffort> &effort, const std::optional<ReasoningEffort> &previous = std::nullopt);
Message tools(const ToolChanges &changes);
Message tool(const std::vector<ToolResultPart> &results);

// Concatenated text of a message's text parts.
std::string text(const Message &message);
// Concatenated text of an assistant message's reasoning parts.
std::string reasoning(const AssistantMessage &message);
// The tool calls in an assistant message, provider-executed ones included.
std::vector<ToolCallPart> toolCalls(const AssistantMessage &message);

// A text part from a string or a whole part without `type`.
TextPart textPart(std::string text, std::optional<CacheHint> cache = std::nullopt,
                  std::optional<NativeMetadata> native = std::nullopt);
ReasoningPart reasoningPart(std::string text, std::optional<std::string> encrypted = std::nullopt,
                            std::optional<CacheHint> cache = std::nullopt,
                            std::optional<NativeMetadata> native = std::nullopt);
EffortPart effortPart(std::optional<ReasoningEffort> effort = std::nullopt,
                      std::optional<ReasoningEffort> previous = std::nullopt);

struct ToolChoice {
  // "auto" | "none" | "required" | "tool"
  std::string type = "auto";
  std::optional<std::string> name;
  std::optional<bool> disableParallelToolUse;

  bool operator==(const ToolChoice &) const = default;
};

// A normalized text request.
template <class Model>
struct LLMRequest : BaseRequest<Model>, GenerationOptionsFields {
  std::vector<SystemPart> system;
  std::vector<Message> messages;
  std::vector<ToolEntry> tools;
  std::optional<ToolChoice> toolChoice;
  std::optional<CachePolicy> cache;
  // Stable cache affinity for protocols with provider-managed prompt caching.
  std::optional<std::string> affinity;
  // Emit a `raw` event with each provider frame before the events parsed from it.
  bool includeRaw = false;
};

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::SystemPart> {
  static lazycode::ai::schema::SystemPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::SystemPart &value);
};

template <>
struct Codec<lazycode::ai::schema::TextPart> {
  static lazycode::ai::schema::TextPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::TextPart &value);
};

template <>
struct Codec<lazycode::ai::schema::MediaPart> {
  static lazycode::ai::schema::MediaPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::MediaPart &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolCallPart> {
  static lazycode::ai::schema::ToolCallPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolCallPart &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolResultPart> {
  static lazycode::ai::schema::ToolResultPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolResultPart &value);
};

template <>
struct Codec<lazycode::ai::schema::ReasoningPart> {
  static lazycode::ai::schema::ReasoningPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ReasoningPart &value);
};

template <>
struct Codec<lazycode::ai::schema::CompactionPart> {
  static lazycode::ai::schema::CompactionPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::CompactionPart &value);
};

template <>
struct Codec<lazycode::ai::schema::EffortPart> {
  static lazycode::ai::schema::EffortPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::EffortPart &value);
};

template <>
struct Codec<lazycode::ai::schema::ContentPart> {
  static lazycode::ai::schema::ContentPart decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ContentPart &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolChanges> {
  static lazycode::ai::schema::ToolChanges decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolChanges &value);
};

template <>
struct Codec<lazycode::ai::schema::SystemMessage> {
  static lazycode::ai::schema::SystemMessage decode(const Json &value);
  static Json encode(const lazycode::ai::schema::SystemMessage &value);
};

template <>
struct Codec<lazycode::ai::schema::UserMessage> {
  static lazycode::ai::schema::UserMessage decode(const Json &value);
  static Json encode(const lazycode::ai::schema::UserMessage &value);
};

template <>
struct Codec<lazycode::ai::schema::AssistantMessage> {
  static lazycode::ai::schema::AssistantMessage decode(const Json &value);
  static Json encode(const lazycode::ai::schema::AssistantMessage &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolMessage> {
  static lazycode::ai::schema::ToolMessage decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolMessage &value);
};

template <>
struct Codec<lazycode::ai::schema::Message> {
  static lazycode::ai::schema::Message decode(const Json &value);
  static Json encode(const lazycode::ai::schema::Message &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolChoice> {
  static lazycode::ai::schema::ToolChoice decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolChoice &value);
};

}  // namespace lazycode::schema
