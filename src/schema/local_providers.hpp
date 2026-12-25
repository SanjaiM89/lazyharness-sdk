#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"

namespace lazycode::schema::local_providers {

// The common model spec returned by local provider discovery, matching the
// upstream LocalModel shape.
struct LocalModel {
  std::string id;
  std::optional<std::string> name;
  std::optional<std::string> family;
  std::optional<bool> tools;
  std::optional<bool> vision;
  std::optional<int64_t> context;
  std::optional<std::string> type;

  bool operator==(const LocalModel &) const = default;
};

// The endpoint state resolved from layered provider settings, matching the
// upstream `configured` helper. `root` and `endpoint()` are present only for a
// parseable http/https base URL.
struct ResolvedSource {
  std::string baseURL;
  std::optional<std::string> apiKey;
  bool explicit_ = false;
  std::optional<std::string> root;

  bool hasEndpoint() const { return root.has_value(); }
  std::optional<std::string> endpoint(std::string_view path) const {
    if (!root) return std::nullopt;
    return *root + std::string(path);
  }

  bool operator==(const ResolvedSource &) const = default;
};

// Folds provider settings for `providerID` and derives the base URL, API key,
// and suffix-stripped endpoint base. `origin` supplies the default
// `<origin>/v1`; `stripPathSuffixPattern` is an ECMAScript regex matching the
// trailing suffix removed from the URL path (default `/v1$`).
ResolvedSource configured(const std::vector<config::Entry> &entries, const std::string &providerID,
                          const std::optional<std::string> &origin,
                          std::string_view stripPathSuffixPattern = "/v1$");

// --- LM Studio ---------------------------------------------------------

struct LmStudioRemoteModel {
  std::string type;
  std::string key;
  std::string display_name;
  std::optional<std::string> architecture;
  std::vector<int64_t> loaded_context_lengths;
  std::optional<int64_t> max_context_length;
  std::optional<bool> capabilities_vision;
  std::optional<bool> capabilities_trained_for_tool_use;
  std::optional<bool> has_vision_adapter;

  bool operator==(const LmStudioRemoteModel &) const = default;
};

// Strictly decodes `/api/v1/models`, keeps `llm`/`decision` models with a
// non-empty key, and sorts them by key.
std::vector<LmStudioRemoteModel> parseLmStudioModels(const Json &value);
LocalModel lmStudioModel(const LmStudioRemoteModel &item);

// --- vLLM --------------------------------------------------------------

struct VllmRemoteModel {
  std::string id;
  std::string owned_by;
  std::optional<int64_t> max_model_len;

  bool operator==(const VllmRemoteModel &) const = default;
};

// Strictly decodes `/v1/models`, keeps models owned by `vllm` with a
// non-empty id, and sorts them by id.
std::vector<VllmRemoteModel> parseVllmModels(const Json &value);
LocalModel vllmModel(const VllmRemoteModel &item);

// --- Ollama ------------------------------------------------------------

struct OllamaDetails {
  std::optional<std::string> parent_model;
  std::string format;
  std::string family;
  std::optional<std::vector<std::string>> families;
  std::string parameter_size;
  std::string quantization_level;

  bool operator==(const OllamaDetails &) const = default;
};

struct OllamaSummary {
  std::string name;
  std::string model;
  std::optional<std::string> remote_model;
  std::optional<std::string> remote_host;
  std::string modified_at;
  int64_t size = 0;
  std::string digest;
  OllamaDetails details;

  bool operator==(const OllamaSummary &) const = default;
};

struct OllamaShow {
  std::optional<std::string> parameters;
  std::optional<std::string> license;
  std::optional<std::string> modified_at;
  std::optional<OllamaDetails> details;
  std::optional<std::string> template_;
  std::optional<std::vector<std::string>> capabilities;
  std::optional<Json> model_info;

  bool operator==(const OllamaShow &) const = default;
};

// Strictly decodes `/api/tags`, keeps entries with a non-empty `model`, and
// sorts them by model.
std::vector<OllamaSummary> parseOllamaTags(const Json &value);

// Strictly decodes `/api/show`; every field is optional in the response.
OllamaShow parseOllamaShow(const Json &value);
Json ollamaShowBody(const std::string &model);

struct OllamaDiscovered {
  OllamaSummary summary;
  OllamaShow show;

  bool operator==(const OllamaDiscovered &) const = default;
};

LocalModel ollamaModel(const OllamaDiscovered &item);

}  // namespace lazycode::schema::local_providers
