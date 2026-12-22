#include "schema/model_compatibility.hpp"

namespace lazycode::schema::model_compatibility {

std::string_view toString(MaxTokensField value) {
  return value == MaxTokensField::max_completion_tokens ? "max_completion_tokens" : "max_tokens";
}

std::optional<MaxTokensField> maxTokensFieldFromString(std::string_view value) {
  if (value == "max_completion_tokens") return MaxTokensField::max_completion_tokens;
  if (value == "max_tokens") return MaxTokensField::max_tokens;
  return std::nullopt;
}

std::string_view toString(MediaInput value) {
  switch (value) {
    case MediaInput::assets: return "assets";
    case MediaInput::state: return "state";
    case MediaInput::root: return "root";
  }
  return "root";
}

std::optional<MediaInput> mediaInputFromString(std::string_view value) {
  if (value == "assets") return MediaInput::assets;
  if (value == "state") return MediaInput::state;
  if (value == "root") return MediaInput::root;
  return std::nullopt;
}

std::string_view toString(CacheFormat value) { return value == CacheFormat::anthropic ? "anthropic" : "alibaba"; }

std::optional<CacheFormat> cacheFormatFromString(std::string_view value) {
  if (value == "anthropic") return CacheFormat::anthropic;
  if (value == "alibaba") return CacheFormat::alibaba;
  return std::nullopt;
}

}  // namespace lazycode::schema::model_compatibility

namespace lazycode::schema {
namespace mc = model_compatibility;

mc::MaxTokensField Codec<mc::MaxTokensField>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = mc::maxTokensFieldFromString(text);
  if (!parsed) detail::mismatch("a max tokens field", value);
  return *parsed;
}

Json Codec<mc::MaxTokensField>::encode(mc::MaxTokensField value) { return std::string(mc::toString(value)); }

mc::MediaInput Codec<mc::MediaInput>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = mc::mediaInputFromString(text);
  if (!parsed) detail::mismatch("a media input", value);
  return *parsed;
}

Json Codec<mc::MediaInput>::encode(mc::MediaInput value) { return std::string(mc::toString(value)); }

mc::CacheFormat Codec<mc::CacheFormat>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = mc::cacheFormatFromString(text);
  if (!parsed) detail::mismatch("a cache format", value);
  return *parsed;
}

Json Codec<mc::CacheFormat>::encode(mc::CacheFormat value) { return std::string(mc::toString(value)); }

mc::Compatibility Codec<mc::Compatibility>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mc::Compatibility out;
  out.reasoningField = fields.optional<std::string>("reasoningField");
  out.requireReasoning = fields.optional<bool>("requireReasoning");
  out.maxTokensField = fields.optional<mc::MaxTokensField>("maxTokensField");
  out.requireFinishReason = fields.optional<bool>("requireFinishReason");
  out.requireAssistantAfterTool = fields.optional<bool>("requireAssistantAfterTool");
  out.supportsPromptCacheKey = fields.optional<bool>("supportsPromptCacheKey");
  out.streamUsage = fields.optional<bool>("streamUsage");
  out.cacheFormat = fields.optional<mc::CacheFormat>("cacheFormat");
  out.requireSignature = fields.optional<bool>("requireSignature");
  out.supportsThinkingBlockBinding = fields.optional<bool>("supportsThinkingBlockBinding");
  out.supportsEffortUpdates = fields.optional<bool>("supportsEffortUpdates");
  out.supportsSystemUpdates = fields.optional<bool>("supportsSystemUpdates");
  out.mediaInput = fields.optional<mc::MediaInput>("mediaInput");
  return out;
}

Json Codec<mc::Compatibility>::encode(const mc::Compatibility &value) {
  Json out = Json::object();
  put(out, "reasoningField", value.reasoningField);
  put(out, "requireReasoning", value.requireReasoning);
  put(out, "maxTokensField", value.maxTokensField);
  put(out, "requireFinishReason", value.requireFinishReason);
  put(out, "requireAssistantAfterTool", value.requireAssistantAfterTool);
  put(out, "supportsPromptCacheKey", value.supportsPromptCacheKey);
  put(out, "streamUsage", value.streamUsage);
  put(out, "cacheFormat", value.cacheFormat);
  put(out, "requireSignature", value.requireSignature);
  put(out, "supportsThinkingBlockBinding", value.supportsThinkingBlockBinding);
  put(out, "supportsEffortUpdates", value.supportsEffortUpdates);
  put(out, "supportsSystemUpdates", value.supportsSystemUpdates);
  put(out, "mediaInput", value.mediaInput);
  return out;
}

mc::ProviderCompatibility Codec<mc::ProviderCompatibility>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mc::ProviderCompatibility out;
  out.reasoningField = fields.optional<std::string>("reasoningField");
  out.requireReasoning = fields.optional<bool>("requireReasoning");
  out.maxTokensField = fields.optional<mc::MaxTokensField>("maxTokensField");
  out.requireFinishReason = fields.optional<bool>("requireFinishReason");
  out.requireAssistantAfterTool = fields.optional<bool>("requireAssistantAfterTool");
  out.supportsPromptCacheKey = fields.optional<bool>("supportsPromptCacheKey");
  out.streamUsage = fields.optional<bool>("streamUsage");
  out.cacheFormat = fields.optional<mc::CacheFormat>("cacheFormat");
  out.requireSignature = fields.optional<bool>("requireSignature");
  out.mediaInput = fields.optional<mc::MediaInput>("mediaInput");
  return out;
}

Json Codec<mc::ProviderCompatibility>::encode(const mc::ProviderCompatibility &value) {
  Json out = Json::object();
  put(out, "reasoningField", value.reasoningField);
  put(out, "requireReasoning", value.requireReasoning);
  put(out, "maxTokensField", value.maxTokensField);
  put(out, "requireFinishReason", value.requireFinishReason);
  put(out, "requireAssistantAfterTool", value.requireAssistantAfterTool);
  put(out, "supportsPromptCacheKey", value.supportsPromptCacheKey);
  put(out, "streamUsage", value.streamUsage);
  put(out, "cacheFormat", value.cacheFormat);
  put(out, "requireSignature", value.requireSignature);
  put(out, "mediaInput", value.mediaInput);
  return out;
}

}  // namespace lazycode::schema
