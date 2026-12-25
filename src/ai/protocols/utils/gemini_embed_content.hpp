#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ai/embedding.hpp"
#include "ai/protocols/utils/gemini_generate_content.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// What Gemini `batchEmbedContents` and Vertex `embedContent` share: content
// parts, request option fields and usage metadata/decoding.
namespace lazycode::ai::protocols::utils::gemini_embed_content {

using Json = lazycode::schema::Json;

struct Values {
  std::vector<double> values;

  bool operator==(const Values &) const = default;
};

// Embedding usage metadata: `promptTokenCount` is optional and, unlike the
// generateContent metadata, null is not accepted. Unknown fields stay in
// `rest`.
struct UsageMetadata {
  std::optional<double> promptTokenCount;
  std::optional<gemini_generate_content::ModalityTokenCounts> promptTokenDetails;
  Json rest = Json::object();

  bool operator==(const UsageMetadata &) const = default;
};

// One embedding value as its own content: a string is text; media uses the
// shared Gemini media part shape inside `parts`.
struct Content {
  std::vector<Json> parts;

  bool operator==(const Content &) const = default;
};

lazycode::Result<Content, schema::AIError> content(const std::string &name, const embedding::Value &value);

// Per-value options: `taskType` from `inputType`, `outputDimensionality` from
// dimensions, then request-native fields overriding both.
Json config(const embedding::Request &request);

// Only a metadata object with a prompt token count produces usage.
std::optional<schema::Usage> usage(const std::optional<UsageMetadata> &metadata);

}  // namespace lazycode::ai::protocols::utils::gemini_embed_content

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::protocols::utils::gemini_embed_content::Values> {
  static lazycode::ai::protocols::utils::gemini_embed_content::Values decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::gemini_embed_content::Values &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::gemini_embed_content::UsageMetadata> {
  static lazycode::ai::protocols::utils::gemini_embed_content::UsageMetadata decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::gemini_embed_content::UsageMetadata &value);
};

}  // namespace lazycode::schema
