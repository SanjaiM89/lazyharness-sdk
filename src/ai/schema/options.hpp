#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ai/schema/ids.hpp"
#include "schema/codec.hpp"
#include "schema/model_compatibility.hpp"

namespace lazycode::ai::schema {

using Json = lazycode::schema::Json;
// JSON object values. Upstream's JsonObject, NativeOptions, NativeMetadata and
// JsonSchema are all records; the port keeps them as JSON objects so unknown
// keys pass through.
using JsonObject = Json;
using JsonSchema = Json;
using NativeOptions = Json;
using NativeMetadata = Json;

// Deep-merge JSON records; later items win, nested records merge by key, and
// an empty result is nullopt. `nullopt` items are skipped.
std::optional<Json> mergeJsonRecords(const std::vector<std::optional<Json>> &items);
std::optional<NativeOptions> mergeNativeOptions(const std::vector<std::optional<NativeOptions>> &items);

// Milliseconds for an HTTP timeout, or false to disable it.
using HttpTimeout = std::variant<double, bool>;
bool isValidHttpTimeout(const HttpTimeout &value);

inline constexpr double DEFAULT_HTTP_TIMEOUT_MS = 300000;
inline constexpr double DEFAULT_CHUNK_TIMEOUT_MS = 900000;

// `Content-Encoding` for JSON request bodies; `none` sends plain JSON.
enum class RequestEncoding { zstd, gzip, none };
std::string_view toString(RequestEncoding value);
std::optional<RequestEncoding> requestEncodingFromString(std::string_view value);

// PEM client certificate and private key, with the passphrase of an
// encrypted key.
struct ClientTls {
  std::string cert;
  std::string key;
  std::optional<std::string> passphrase;

  bool operator==(const ClientTls &) const = default;
};

using Milliseconds = std::chrono::milliseconds;
// A duration, false to disable the phase, or an Effect-style duration string.
using TimeoutValue = std::variant<Milliseconds, bool, std::string>;

// Per-phase time limits.
struct TimeoutConfig {
  std::optional<TimeoutValue> total;
  std::optional<TimeoutValue> headers;
  std::optional<TimeoutValue> chunk;

  bool operator==(const TimeoutConfig &) const = default;
};

// A limit for the whole request, false to disable it, or per-phase limits.
// Strings are Effect-style duration inputs such as "5 minutes".
using RequestTimeout = std::variant<Milliseconds, bool, std::string, TimeoutConfig>;

// Per-phase limits with defaults applied; a disabled phase is nullopt
// (unbounded).
struct Timeouts {
  std::optional<Milliseconds> total;
  std::optional<Milliseconds> headers;
  std::optional<Milliseconds> chunk;

  bool operator==(const Timeouts &) const = default;
};

TimeoutConfig timeoutConfig(const std::optional<RequestTimeout> &timeout);
std::optional<Timeouts> parseTimeouts(const std::optional<RequestTimeout> &timeout);
// nullopt means unbounded; throws for an invalid input.
std::optional<Milliseconds> decodeTimeout(const std::optional<RequestTimeout> &timeout,
                                          std::optional<Milliseconds> fallback);
extern const Timeouts DEFAULT_TIMEOUTS;

// HTTP settings shared by requests, models and routes.
struct HttpOptions {
  // Merged over the provider's headers; these win.
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<RequestTimeout> timeout;
  std::optional<std::map<std::string, std::string>> query;
  // Deep-merged over the provider-native JSON body.
  std::optional<Json> body;
  std::optional<RequestEncoding> encoding;
  std::optional<ClientTls> tls;

  bool operator==(const HttpOptions &) const = default;
};

// HTTP settings for one request. Upstream's `fetch` override has no port
// equivalent: every request goes through the one HTTP client.
struct RequestHttpOptions : HttpOptions {
  bool operator==(const RequestHttpOptions &) const = default;
};

// Deployment transport settings of models and APIs.
struct TransportOptions {
  std::optional<HttpOptions> http;

  bool operator==(const TransportOptions &) const = default;
};

// Merge transport settings; later items win, headers, query and body merge by
// key.
struct MergedTransport {
  std::optional<HttpOptions> http;
};
MergedTransport mergeTransport(const std::vector<std::optional<HttpOptions>> &items);

// The fields every request shares, whatever its modality.
template <class Model>
struct BaseRequest {
  Model model;
  std::optional<NativeOptions> native;
  std::optional<RequestHttpOptions> http;
  std::optional<std::string> apiKey;
};

// Portable sampling knobs. `fields` is the ordered key list upstream's
// `GenerationOptions.fields` exposes.
struct GenerationOptions {
  static constexpr std::array<std::string_view, 8> fields = {
      "maxTokens",      "temperature", "topP",     "topK",
      "frequencyPenalty", "presencePenalty", "seed", "stop",
  };
};

struct GenerationOptionsFields {
  std::optional<double> maxTokens;
  std::optional<double> temperature;
  std::optional<double> topP;
  std::optional<double> topK;
  std::optional<double> frequencyPenalty;
  std::optional<double> presencePenalty;
  std::optional<double> seed;
  std::optional<std::vector<std::string>> stop;

  bool operator==(const GenerationOptionsFields &) const = default;
};

// Pick the generation knobs out of each item; later items win per knob.
GenerationOptionsFields mergeGeneration(const std::vector<std::optional<GenerationOptionsFields>> &items);

// Options a model applies under each request: the same keys as a request,
// and the request wins.
struct ModelOptions : TransportOptions {
  std::optional<NativeOptions> native;

  bool operator==(const ModelOptions &) const = default;
};

// A language model's options, which also carry the portable sampling knobs.
struct RequestOptions : ModelOptions, GenerationOptionsFields {
  bool operator==(const RequestOptions &) const = default;
};

std::optional<RequestOptions> mergeRequestOptions(const std::vector<std::optional<RequestOptions>> &items);

// Provider-defined string enums: known values document the common cases,
// any string is accepted.
inline constexpr std::string_view ReasoningEfforts[] = {"none", "minimal", "low",
                                                       "medium", "high", "xhigh", "max"};
using ReasoningEffort = std::string;

// Tool schema sanitizer for a model family; `none` opts out of defaults.
enum class LanguageModelSanitizerCompatibility { gemini, moonshot, none };
std::string_view toString(LanguageModelSanitizerCompatibility value);
std::optional<LanguageModelSanitizerCompatibility> sanitizerCompatibilityFromString(std::string_view value);

// How the model's endpoint departs from its protocol on the wire.
struct LanguageModelCompatibility {
  std::optional<LanguageModelSanitizerCompatibility> sanitizer;
  std::optional<std::string> reasoningField;
  std::optional<bool> requireReasoning;
  std::optional<lazycode::schema::model_compatibility::MaxTokensField> maxTokensField;
  std::optional<bool> requireFinishReason;
  std::optional<bool> requireAssistantAfterTool;
  std::optional<bool> requireAssistantContent;
  std::optional<bool> zaiToolStream;
  std::optional<bool> requireSignature;

  bool operator==(const LanguageModelCompatibility &) const = default;
};

// What the model accepts on its API. Unset fields keep the protocol default.
struct Capabilities {
  struct Tools {
    std::optional<bool> supported;
    std::optional<bool> strict;
    std::optional<std::vector<std::string>> choice;
    std::optional<bool> search;
    std::optional<std::vector<std::string>> freeform;
    std::optional<std::vector<std::string>> updates;
    std::optional<bool> async;

    bool operator==(const Tools &) const = default;
  };
  struct ReasoningDefault {
    // "toggle" | "effort" | "budget"
    std::string type;
    Json value;

    bool operator==(const ReasoningDefault &) const = default;
  };
  struct ReasoningBudget {
    std::optional<double> min;
    std::optional<double> max;

    bool operator==(const ReasoningBudget &) const = default;
  };
  struct Reasoning {
    std::optional<bool> supported;
    std::optional<ReasoningDefault> default_;
    std::optional<bool> toggle;
    std::optional<std::vector<ReasoningEffort>> effort;
    std::optional<ReasoningBudget> budget;
    std::optional<bool> updates;
    std::optional<bool> blockBinding;

    bool operator==(const Reasoning &) const = default;
  };
  struct CacheImplicit {
    std::optional<std::vector<std::string>> ttl;
    std::optional<double> minTokens;

    bool operator==(const CacheImplicit &) const = default;
  };
  struct CacheExplicit {
    std::optional<std::vector<std::string>> ttl;
    std::optional<double> maxBreakpoints;
    std::optional<std::vector<std::string>> targets;
    std::optional<double> minTokens;

    bool operator==(const CacheExplicit &) const = default;
  };
  struct Cache {
    std::optional<std::variant<bool, CacheImplicit>> implicit;
    std::optional<bool> affinity;
    std::optional<std::variant<bool, CacheExplicit>> explicit_;
    std::optional<bool> policy;

    bool operator==(const Cache &) const = default;
  };

  std::optional<Tools> tools;
  std::optional<Reasoning> reasoning;
  std::optional<std::variant<bool, Cache>> cache;
  std::optional<bool> structuredOutput;
  std::optional<bool> temperature;
  std::optional<bool> topP;
  std::optional<bool> topK;
  std::optional<bool> systemUpdates;
  std::optional<bool> store;
  std::optional<bool> streamUsage;
  std::optional<std::vector<std::string>> serviceTier;

  bool operator==(const Capabilities &) const = default;
};

// Capability layers merged in order: a later layer's fields replace an
// earlier one's, one level deep.
std::optional<Capabilities> mergeCapabilities(const std::vector<std::optional<Capabilities>> &layers);

// A model's token limits.
struct Limits {
  std::optional<double> context;
  std::optional<double> input;
  std::optional<double> output;

  bool operator==(const Limits &) const = default;
};

// When a price applies: every listed condition holds, and all/any/not combine
// more.
struct CostCondition {
  std::optional<Json> equals;
  std::optional<std::vector<Json>> in;
  std::optional<Json> gt;
  std::optional<Json> gte;
  std::optional<Json> lt;
  std::optional<Json> lte;
  std::optional<int64_t> minItems;

  bool operator==(const CostCondition &) const = default;
};

struct CostWhen {
  // Conditions by their upstream key name (context, duration, ...).
  std::map<std::string, CostCondition> conditions;
  std::vector<CostWhen> all;
  std::vector<CostWhen> any;
  // Recursive, so held by pointer.
  std::shared_ptr<CostWhen> not_;

  bool operator==(const CostWhen &) const = default;
};

// A factor for every price, or one per modality or price.
using CostFactor = Json;

struct CachePrices {
  std::optional<double> read;
  // A cache write price, or one per cache lifetime in provider order: the
  // first listed lifetime is the fallback.
  std::optional<std::variant<double, std::vector<std::pair<std::string, double>>>> write;
  std::optional<double> storage;

  bool operator==(const CachePrices &) const = default;
};

struct InputPrices {
  double price = 0;
  std::optional<CachePrices> cache;
  // The `explicit` cache prices, nested under `cache` upstream.
  std::optional<CachePrices> explicit_;
  // "token" when unset.
  std::optional<std::string> unit;
  // CostWhen-gated partial price records, merged over the price in order.
  std::optional<Json> overrides;

  bool operator==(const InputPrices &) const = default;
};

struct OutputPrices {
  double price = 0;
  std::optional<double> reasoning;
  std::optional<std::string> unit;
  std::optional<Json> overrides;

  bool operator==(const OutputPrices &) const = default;
};

struct ModalityCost {
  std::optional<InputPrices> input;
  std::optional<OutputPrices> output;

  bool operator==(const ModalityCost &) const = default;
};

// What a model costs: USD per million units of `unit` (tokens when unset).
struct Cost {
  std::optional<ModalityCost> text;
  std::optional<ModalityCost> image;
  std::optional<ModalityCost> audio;
  std::optional<ModalityCost> video;
  std::optional<Json> webSearch;
  std::optional<Json> multipliers;

  bool operator==(const Cost &) const = default;
};

// What a model takes and returns: text, a media kind, or a MIME type.
struct Modalities {
  std::vector<std::string> input;
  std::vector<std::string> output;

  bool operator==(const Modalities &) const = default;
};

// Provider cache lifetime such as "5m", "30m", "1h" or "24h".
using CacheTTL = std::string;
bool isValidCacheTTL(std::string_view value);

struct CacheHint {
  // "ephemeral" | "persistent"
  std::string type;
  std::optional<CacheTTL> ttl;

  bool operator==(const CacheHint &) const = default;
};

// Auto-placement policy for prompt caching.
struct CachePolicyObject {
  std::optional<bool> tools;
  std::optional<bool> system;
  // false | "latest-user-message" | "latest-assistant" | { tail }
  std::optional<Json> messages;
  std::optional<CacheTTL> ttl;

  bool operator==(const CachePolicyObject &) const = default;
};

// "auto", "none", or a placement object.
using CachePolicy = std::variant<std::string, CachePolicyObject>;

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::GenerationOptionsFields> {
  static lazycode::ai::schema::GenerationOptionsFields decode(const Json &value);
  static Json encode(const lazycode::ai::schema::GenerationOptionsFields &value);
};

template <>
struct Codec<lazycode::ai::schema::CacheHint> {
  static lazycode::ai::schema::CacheHint decode(const Json &value);
  static Json encode(const lazycode::ai::schema::CacheHint &value);
};

template <>
struct Codec<lazycode::ai::schema::CachePolicyObject> {
  static lazycode::ai::schema::CachePolicyObject decode(const Json &value);
  static Json encode(const lazycode::ai::schema::CachePolicyObject &value);
};

template <>
struct Codec<lazycode::ai::schema::CachePolicy> {
  static lazycode::ai::schema::CachePolicy decode(const Json &value);
  static Json encode(const lazycode::ai::schema::CachePolicy &value);
};

}  // namespace lazycode::schema
