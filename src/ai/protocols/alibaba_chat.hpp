#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Alibaba's Chat Completions dialect.
namespace lazycode::ai::protocols::alibaba_chat {

using Json = lazycode::schema::Json;

struct Thinking {
  std::string type;

  bool operator==(const Thinking &) const = default;
};

struct ResponseFormat {
  std::string type;
  std::optional<Json> jsonSchema;

  bool operator==(const ResponseFormat &) const = default;
};

struct SearchOptions {
  std::optional<bool> forcedSearch;
  std::optional<std::string> searchStrategy;
  std::optional<bool> enableSearchExtension;

  bool operator==(const SearchOptions &) const = default;
};

struct Options {
  std::optional<std::string> reasoningEffort;
  std::optional<bool> enableThinking;
  std::optional<int64_t> thinkingBudget;
  std::optional<bool> preserveThinking;
  std::optional<bool> clearThinking;
  std::optional<Thinking> thinking;
  std::optional<bool> toolStream;
  std::optional<bool> parallelToolCalls;
  std::optional<double> repetitionPenalty;
  std::optional<ResponseFormat> responseFormat;
  std::optional<bool> enableSearch;
  std::optional<SearchOptions> searchOptions;

  bool operator==(const Options &) const = default;
};

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input);

inline const std::vector<std::string> nativeKeys = {
    "reasoningEffort", "enableThinking", "thinkingBudget", "preserveThinking", "clearThinking",
    "thinking",        "toolStream",     "parallelToolCalls", "repetitionPenalty", "responseFormat",
    "enableSearch",    "searchOptions"};

schema::LanguageModelCompatibility compatibility();

schema::Capabilities capabilities();

route::LanguageProtocol protocol();

api::LanguageApi api();

}  // namespace lazycode::ai::protocols::alibaba_chat
