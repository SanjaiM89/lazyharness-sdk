#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ai/route/auth.hpp"
#include "ai/schema/options.hpp"
#include "schema/model_compatibility.hpp"

// What a model does with an API, the host facts an API shows and the `with`
// merging a host applies. The full record (protocols, transports) grows here as
// the route layer lands.
namespace lazycode::ai::api {

// What a model does with an API.
enum class Kind { language, image, speech, transcription, video, decision, embedding };

std::string_view toString(Kind kind);
std::optional<Kind> kindFromString(std::string_view value);

using StringRecord = std::map<std::string, std::string>;

// A default every model on an API starts from, fixed or by model ID.
template <class A>
struct ByModel {
  std::optional<A> fixed;
  std::function<std::optional<A>(const std::string &)> byID;

  ByModel() = default;
  ByModel(A value) : fixed(std::move(value)) {}
  ByModel(std::function<std::optional<A>(const std::string &)> function) : byID(std::move(function)) {}

  std::optional<A> at(const std::string &modelID) const { return byID ? byID(modelID) : fixed; }
  [[nodiscard]] bool isFunction() const { return static_cast<bool>(byID); }
};

// What `with` sets on any API: where one host serves it and how it
// authenticates.
struct HostSettings {
  std::optional<std::string> baseURL;
  std::optional<StringRecord> query;
  std::optional<route::auth::Authentication> auth;
  std::optional<std::string> metadataKey;
};

// What `with` sets on a language API. Options, capabilities and compatibility
// merge over the API's.
struct LanguageSettings : HostSettings {
  std::optional<ByModel<schema::RequestOptions>> options;
  std::optional<ByModel<schema::Capabilities>> capabilities;
  std::optional<ByModel<schema::LanguageModelCompatibility>> compatibility;
};

// What `with` sets on a media, decision or embedding API. Headers merge over
// the API's.
struct MediaSettings : HostSettings {
  std::optional<StringRecord> headers;
};

// The compaction a language API's models support, as plain data.
struct CompactionCapability {
  bool endpoint = false;
  bool trigger = false;

  bool operator==(const CompactionCapability &) const = default;
};

// A base URL, or a thunk that builds one when a model is made.
using BaseURL = std::variant<std::string, std::function<std::optional<std::string>(const std::string &modelID)>>;

// The protocol and transport behind a built-in language API. Defined in
// route/wire.hpp once the route request type exists; the API holds it by
// pointer so the model record stays acyclic.
struct LanguageWire;
// The protocol and endpoint behind a built-in embedding API. Defined in
// route/media.hpp.
struct EmbeddingWire;

// The function behind a language API built by `Api.make`. Defined in
// route/client.hpp, where the request and transport types are known.
struct CustomRun;

// The host facts a model's API shows: read-only, and set once known.
struct Host {
  // Where requests go; unset only when the API names no host. A thunk builds
  // it for a model ID, and view() resolves it to a plain string.
  std::optional<BaseURL> baseURL;
  // `native` namespace this API's models emit and read.
  std::optional<std::string> metadataKey;
  // `native` keys the API types; every other key is sent as written. Empty
  // for media APIs and for an API that reads `native` itself.
  std::vector<std::string> nativeKeys;

  bool operator==(const Host &) const = default;
};

// A language API: its name, host facts, what a host set and `with`.
struct LanguageApi {
  std::string name;
  Kind kind = Kind::language;
  Host host;
  std::optional<StringRecord> query;
  std::optional<route::auth::Authentication> auth;
  std::optional<ByModel<schema::RequestOptions>> options;
  std::optional<ByModel<schema::Capabilities>> capabilities;
  std::optional<ByModel<schema::LanguageModelCompatibility>> compatibility;
  std::optional<CompactionCapability> compact;
  // The protocol and transport behind a built-in API; unset for one from a
  // function.
  std::shared_ptr<LanguageWire> wire;
  // The stream function of an API built by `Api.make`; unset for a built-in.
  std::shared_ptr<CustomRun> run;
};

// A media API: its name, kind, host facts, what a host set and `with`.
struct MediaApi {
  std::string name;
  Kind kind = Kind::image;
  Host host;
  std::optional<StringRecord> query;
  std::optional<route::auth::Authentication> auth;
  std::optional<StringRecord> headers;
};

// Host quirks a decision protocol adapts to (decision.ts's
// DecisionModelCompatibility): where a System One host reads media.
struct DecisionModelCompatibility {
  std::optional<lazycode::schema::model_compatibility::MediaInput> mediaInput;

  bool operator==(const DecisionModelCompatibility &) const = default;
};

// What `with` sets on a decision API.
struct DecisionSettings : MediaSettings {
  std::optional<DecisionModelCompatibility> compatibility;
};

// A decision API.
struct DecisionApi {
  std::string name;
  Kind kind = Kind::decision;
  Host host;
  std::optional<StringRecord> query;
  std::optional<route::auth::Authentication> auth;
  std::optional<StringRecord> headers;
  std::optional<DecisionModelCompatibility> compatibility;
};

// What `with` sets on an embedding API.
struct EmbeddingSettings : MediaSettings {
  std::optional<ByModel<std::size_t>> maxValues;
};

// An embedding API.
struct EmbeddingApi {
  std::string name;
  Kind kind = Kind::embedding;
  Host host;
  std::optional<StringRecord> query;
  std::optional<route::auth::Authentication> auth;
  std::optional<StringRecord> headers;
  std::optional<ByModel<std::size_t>> maxValues;
  // The protocol and endpoint behind a built-in API; unset when it has none.
  std::shared_ptr<EmbeddingWire> wire;
};

// Any API, as providers list them.
using AnyApi = std::variant<LanguageApi, MediaApi, DecisionApi, EmbeddingApi>;

// The kind of any API.
Kind kindOf(const AnyApi &value);
// The name of any API.
const std::string &nameOf(const AnyApi &value);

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

// Merge two records; the later wins per key, unset values keeping the base.
std::optional<StringRecord> mergeRecord(const std::optional<StringRecord> &base,
                                        const std::optional<StringRecord> &next);

// Merge two by-model defaults: fixed values merge once, and when either is by
// model ID they merge for each model.
template <class A, class Merge>
ByModel<A> mergeByModel(const ByModel<A> &base, const ByModel<A> &next, Merge merge) {
  if (!base.isFunction() && !next.isFunction()) {
    ByModel<A> out;
    out.fixed = merge(base.fixed, next.fixed);
    return out;
  }
  ByModel<A> out;
  out.byID = [base, next, merge](const std::string &modelID) -> std::optional<A> {
    return merge(base.at(modelID), next.at(modelID));
  };
  return out;
}

// Field-wise merge of two compatibility records; the later's set fields win.
std::optional<schema::LanguageModelCompatibility> mergeCompatibility(
    const std::optional<schema::LanguageModelCompatibility> &base,
    const std::optional<schema::LanguageModelCompatibility> &next);

// `patch` applied over `self`, like the `with` every language API carries.
LanguageApi withLanguage(LanguageApi self, const LanguageSettings &patch);

// `patch` applied over `self`, like the `with` every media API carries.
MediaApi withMedia(MediaApi self, const MediaSettings &patch);
DecisionApi withDecision(DecisionApi self, const DecisionSettings &patch);
EmbeddingApi withEmbedding(EmbeddingApi self, const EmbeddingSettings &patch);

}  // namespace lazycode::ai::api
