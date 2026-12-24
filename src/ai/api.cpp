#include "ai/api.hpp"

#include <array>
#include <utility>

namespace lazycode::ai::api {
namespace {

struct KindName {
  Kind kind;
  std::string_view name;
};

constexpr std::array<KindName, 7> KINDS{{
    {Kind::language, "language"},
    {Kind::image, "image"},
    {Kind::speech, "speech"},
    {Kind::transcription, "transcription"},
    {Kind::video, "video"},
    {Kind::decision, "decision"},
    {Kind::embedding, "embedding"},
}};

template <class T>
void overlay(std::optional<T> &base, const std::optional<T> &next) {
  if (next) base = next;
}

}  // namespace

std::string_view toString(Kind kind) {
  for (const auto &entry : KINDS) {
    if (entry.kind == kind) return entry.name;
  }
  return "language";
}

std::optional<Kind> kindFromString(std::string_view value) {
  for (const auto &entry : KINDS) {
    if (entry.name == value) return entry.kind;
  }
  return std::nullopt;
}

Kind kindOf(const AnyApi &value) {
  return std::visit([](const auto &item) { return item.kind; }, value);
}

const std::string &nameOf(const AnyApi &value) {
  return std::visit([](const auto &item) -> const std::string & { return item.name; }, value);
}

std::optional<StringRecord> mergeRecord(const std::optional<StringRecord> &base,
                                        const std::optional<StringRecord> &next) {
  if (!next) return base;
  if (!base) return next;
  StringRecord out = *base;
  for (const auto &[key, value] : *next) out[key] = value;
  return out;
}

std::optional<schema::LanguageModelCompatibility> mergeCompatibility(
    const std::optional<schema::LanguageModelCompatibility> &base,
    const std::optional<schema::LanguageModelCompatibility> &next) {
  if (!base) return next;
  if (!next) return base;
  schema::LanguageModelCompatibility out = *base;
  overlay(out.sanitizer, next->sanitizer);
  overlay(out.reasoningField, next->reasoningField);
  overlay(out.requireReasoning, next->requireReasoning);
  overlay(out.maxTokensField, next->maxTokensField);
  overlay(out.requireFinishReason, next->requireFinishReason);
  overlay(out.requireAssistantAfterTool, next->requireAssistantAfterTool);
  overlay(out.requireAssistantContent, next->requireAssistantContent);
  overlay(out.zaiToolStream, next->zaiToolStream);
  overlay(out.requireSignature, next->requireSignature);
  return out;
}

LanguageApi withLanguage(LanguageApi self, const LanguageSettings &patch) {
  if (patch.baseURL) self.host.baseURL = BaseURL(*patch.baseURL);
  overlay(self.host.metadataKey, patch.metadataKey);
  self.query = mergeRecord(self.query, patch.query);
  overlay(self.auth, patch.auth);
  const auto mergeOptions = [](const std::optional<schema::RequestOptions> &base,
                               const std::optional<schema::RequestOptions> &next) {
    return schema::mergeRequestOptions({base, next});
  };
  const auto mergeCaps = [](const std::optional<schema::Capabilities> &base,
                            const std::optional<schema::Capabilities> &next) {
    return schema::mergeCapabilities({base, next});
  };
  const auto mergeCompat = [](const std::optional<schema::LanguageModelCompatibility> &base,
                              const std::optional<schema::LanguageModelCompatibility> &next) {
    return mergeCompatibility(base, next);
  };
  if (patch.options)
    self.options = self.options ? mergeByModel(*self.options, *patch.options, mergeOptions) : patch.options;
  if (patch.capabilities)
    self.capabilities =
        self.capabilities ? mergeByModel(*self.capabilities, *patch.capabilities, mergeCaps) : patch.capabilities;
  if (patch.compatibility)
    self.compatibility = self.compatibility
                             ? mergeByModel(*self.compatibility, *patch.compatibility, mergeCompat)
                             : patch.compatibility;
  return self;
}

MediaApi withMedia(MediaApi self, const MediaSettings &patch) {
  if (patch.baseURL) self.host.baseURL = BaseURL(*patch.baseURL);
  overlay(self.host.metadataKey, patch.metadataKey);
  self.query = mergeRecord(self.query, patch.query);
  overlay(self.auth, patch.auth);
  self.headers = mergeRecord(self.headers, patch.headers);
  return self;
}

DecisionApi withDecision(DecisionApi self, const DecisionSettings &patch) {
  if (patch.baseURL) self.host.baseURL = BaseURL(*patch.baseURL);
  overlay(self.host.metadataKey, patch.metadataKey);
  self.query = mergeRecord(self.query, patch.query);
  overlay(self.auth, patch.auth);
  self.headers = mergeRecord(self.headers, patch.headers);
  if (patch.compatibility) {
    if (!self.compatibility) {
      self.compatibility = patch.compatibility;
    } else {
      overlay(self.compatibility->mediaInput, patch.compatibility->mediaInput);
    }
  }
  return self;
}

EmbeddingApi withEmbedding(EmbeddingApi self, const EmbeddingSettings &patch) {
  if (patch.baseURL) self.host.baseURL = BaseURL(*patch.baseURL);
  overlay(self.host.metadataKey, patch.metadataKey);
  self.query = mergeRecord(self.query, patch.query);
  overlay(self.auth, patch.auth);
  self.headers = mergeRecord(self.headers, patch.headers);
  if (patch.maxValues) {
    ByModel<std::size_t> next;
    next.fixed = patch.maxValues;
    const auto keepNext = [](const std::optional<std::size_t> &base,
                             const std::optional<std::size_t> &later) { return later ? later : base; };
    self.maxValues = self.maxValues ? mergeByModel(*self.maxValues, next, keepNext) : next;
  }
  return self;
}

}  // namespace lazycode::ai::api
