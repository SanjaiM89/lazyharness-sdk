#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "schema/model_compatibility.hpp"

// What a model does with an API, and the host facts an API shows. The full
// record (protocols, transports, `with` merging) grows here as the route layer
// lands; this part is what models carry.
namespace lazycode::ai::api {

// What a model does with an API.
enum class Kind { language, image, speech, transcription, video, decision, embedding };

std::string_view toString(Kind kind);
std::optional<Kind> kindFromString(std::string_view value);

// The compaction a language API's models support, as plain data.
struct CompactionCapability {
  bool endpoint = false;
  bool trigger = false;

  bool operator==(const CompactionCapability &) const = default;
};

// The host facts a model's API shows: read-only, and set once known.
struct Host {
  // Where requests go; unset only when the API names no host.
  std::optional<std::string> baseURL;
  // `native` namespace this API's models emit and read.
  std::optional<std::string> metadataKey;
  // `native` keys the API types; every other key is sent as written. Empty
  // for media APIs and for an API that reads `native` itself.
  std::vector<std::string> nativeKeys;

  bool operator==(const Host &) const = default;
};

// A language API as models and providers show it.
struct LanguageApi {
  std::string name;
  Host host;
  std::optional<CompactionCapability> compact;

  bool operator==(const LanguageApi &) const = default;
};

// A media API as models and providers show it.
struct MediaApi {
  std::string name;
  Kind kind = Kind::image;
  Host host;

  bool operator==(const MediaApi &) const = default;
};

// Host quirks a decision protocol adapts to (decision.ts's
// DecisionModelCompatibility): where a System One host reads media.
struct DecisionModelCompatibility {
  std::optional<lazycode::schema::model_compatibility::MediaInput> mediaInput;

  bool operator==(const DecisionModelCompatibility &) const = default;
};

// A decision API as models and providers show it.
struct DecisionApi {
  std::string name;
  Kind kind = Kind::decision;
  Host host;

  bool operator==(const DecisionApi &) const = default;
};

// An embedding API as models and providers show it.
struct EmbeddingApi {
  std::string name;
  Kind kind = Kind::embedding;
  Host host;

  bool operator==(const EmbeddingApi &) const = default;
};

// A base URL, or a thunk that builds one when a model is made.
using BaseURL = std::variant<std::string, std::function<std::optional<std::string>(const std::string &modelID)>>;

// A default every model on an API starts from, fixed or by model ID.
template <class A>
struct ByModel {
  std::optional<A> fixed;
  std::function<std::optional<A>(const std::string &)> byID;

  std::optional<A> at(const std::string &modelID) const { return byID ? byID(modelID) : fixed; }
  [[nodiscard]] bool isFunction() const { return static_cast<bool>(byID); }
};

// A per-API default for a model with this ID.
template <class A>
std::optional<A> byModel(const ByModel<A> &value, const std::string &modelID) {
  return value.at(modelID);
}

// The base URL a model with this ID is served at.
inline std::optional<std::string> baseURL(const std::optional<BaseURL> &value, const std::string &modelID) {
  if (!value) return std::nullopt;
  if (const auto *fixed = std::get_if<std::string>(&*value)) return *fixed;
  return std::get<std::function<std::optional<std::string>(const std::string &)>>(*value)(modelID);
}

// Most values one request may carry for a model.
inline std::optional<std::size_t> maxValues(const std::optional<ByModel<std::size_t>> &value,
                                           const std::string &modelID) {
  if (!value) return std::nullopt;
  return value->at(modelID);
}

}  // namespace lazycode::ai::api
