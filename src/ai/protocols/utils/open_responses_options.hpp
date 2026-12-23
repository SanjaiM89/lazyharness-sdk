#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/route/request.hpp"
#include "schema/codec.hpp"

// The typed OpenAI-native options the Responses-shaped protocols read from
// `request.native`. Malformed options are dropped one at a time, so a bad
// `topLogprobs` cannot discard `store` or `reasoningEffort`.
namespace lazycode::ai::protocols::utils::open_responses_options {

using Json = lazycode::schema::Json;

inline constexpr const char *ReasoningEfforts[] = {"none", "minimal", "low", "medium", "high", "xhigh", "max"};
inline constexpr const char *TextVerbosities[] = {"low", "medium", "high"};
inline constexpr const char *ServiceTiers[] = {"auto", "default", "flex", "priority"};
inline constexpr const char *Truncations[] = {"auto", "disabled"};

struct StreamOptions {
  std::optional<bool> includeObfuscation;

  bool operator==(const StreamOptions &) const = default;
};

struct AllowedTools {
  std::vector<std::string> toolNames;
  // "auto" | "none" | "required"
  std::optional<std::string> mode;

  bool operator==(const AllowedTools &) const = default;
};

struct Options {
  std::optional<bool> store;
  std::optional<std::map<std::string, std::string>> metadata;
  std::optional<std::string> safetyIdentifier;
  std::optional<StreamOptions> streamOptions;
  std::optional<double> topLogprobs;
  std::optional<std::string> reasoningEffort;
  std::optional<std::string> reasoningSummary;
  std::optional<std::vector<std::string>> include;
  std::optional<std::string> textVerbosity;
  std::optional<std::string> serviceTier;
  std::optional<std::string> truncation;
  std::optional<AllowedTools> allowedTools;
  std::optional<double> maxToolCalls;
  std::optional<bool> parallelToolCalls;

  bool operator==(const Options &) const = default;
};

// Drop invalid fields one by one.
Options decode(const Json &input);

// decode(request.native), then: an empty `include` is undefined and a
// non-empty allowed-tools list gets mode "auto" by default.
Options resolve(const route::Request &request);

}  // namespace lazycode::ai::protocols::utils::open_responses_options
