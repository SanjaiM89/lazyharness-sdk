#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::model_compatibility {

// Open-ended: providers may carry their own reasoning field name.
using ReasoningField = std::string;

enum class MaxTokensField { max_completion_tokens, max_tokens };
std::string_view toString(MaxTokensField value);
std::optional<MaxTokensField> maxTokensFieldFromString(std::string_view value);

enum class MediaInput { assets, state, root };
std::string_view toString(MediaInput value);
std::optional<MediaInput> mediaInputFromString(std::string_view value);

enum class CacheFormat { anthropic, alibaba };
std::string_view toString(CacheFormat value);
std::optional<CacheFormat> cacheFormatFromString(std::string_view value);

struct Compatibility {
  std::optional<ReasoningField> reasoningField;
  std::optional<bool> requireReasoning;
  std::optional<MaxTokensField> maxTokensField;
  std::optional<bool> requireFinishReason;
  std::optional<bool> requireAssistantAfterTool;
  std::optional<bool> supportsPromptCacheKey;
  std::optional<bool> streamUsage;
  std::optional<CacheFormat> cacheFormat;
  std::optional<bool> requireSignature;
  std::optional<bool> supportsThinkingBlockBinding;
  std::optional<bool> supportsEffortUpdates;
  std::optional<bool> supportsSystemUpdates;
  std::optional<MediaInput> mediaInput;

  bool operator==(const Compatibility &) const = default;
};

// Provider defaults inherited by its models; model-version features stay
// model-only.
struct ProviderCompatibility {
  std::optional<ReasoningField> reasoningField;
  std::optional<bool> requireReasoning;
  std::optional<MaxTokensField> maxTokensField;
  std::optional<bool> requireFinishReason;
  std::optional<bool> requireAssistantAfterTool;
  std::optional<bool> supportsPromptCacheKey;
  std::optional<bool> streamUsage;
  std::optional<CacheFormat> cacheFormat;
  std::optional<bool> requireSignature;
  std::optional<MediaInput> mediaInput;

  bool operator==(const ProviderCompatibility &) const = default;
};

}  // namespace lazycode::schema::model_compatibility

namespace lazycode::schema {

template <>
struct Codec<model_compatibility::MaxTokensField> {
  static model_compatibility::MaxTokensField decode(const Json &value);
  static Json encode(model_compatibility::MaxTokensField value);
};

template <>
struct Codec<model_compatibility::MediaInput> {
  static model_compatibility::MediaInput decode(const Json &value);
  static Json encode(model_compatibility::MediaInput value);
};

template <>
struct Codec<model_compatibility::CacheFormat> {
  static model_compatibility::CacheFormat decode(const Json &value);
  static Json encode(model_compatibility::CacheFormat value);
};

template <>
struct Codec<model_compatibility::Compatibility> {
  static model_compatibility::Compatibility decode(const Json &value);
  static Json encode(const model_compatibility::Compatibility &value);
};

template <>
struct Codec<model_compatibility::ProviderCompatibility> {
  static model_compatibility::ProviderCompatibility decode(const Json &value);
  static Json encode(const model_compatibility::ProviderCompatibility &value);
};

}  // namespace lazycode::schema
