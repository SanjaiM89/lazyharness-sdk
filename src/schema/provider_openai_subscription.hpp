#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::schema::provider_openai_subscription {

// The speeds the subscription sign-ins offer, by model ID suffix, and the tier
// each one asks for. Any other account tier (flex, ...) is never offered.
const std::map<std::string, std::string> &speeds();

// A model candidate with an id and an optional base model id. When `modelID`
// is absent the base is the id itself.
struct ModelRef {
  std::string id;
  std::optional<std::string> modelID;
};

// Whether the account's list allows a model: its base model must be listed,
// and a speed suffix (`-fast`, `-ultrafast`) only when the account offers that
// tier for it. Other suffixes (`-pro`) are never allowed.
bool allowed(const std::map<std::string, std::vector<std::string>> &listed, const ModelRef &model);

struct ServiceTier {
  std::string id;

  bool operator==(const ServiceTier &) const = default;
};

struct ListedModel {
  std::string slug;
  std::string visibility;
  bool supported_in_api = false;
  std::optional<std::vector<ServiceTier>> service_tiers;

  bool operator==(const ListedModel &) const = default;
};

struct ListedResponse {
  std::vector<ListedModel> models;

  bool operator==(const ListedResponse &) const = default;
};

// Strictly decodes the account models response; throws `DecodeFailure` on shape
// mismatch.
ListedResponse parseListed(const Json &value);

// Filters the account's listed models to `visibility == "list"` and
// `supported_in_api`, mapping each slug to its sorted service tier IDs. A
// response with no visible models fails with "The account lists no models".
lazycode::Result<std::map<std::string, std::vector<std::string>>, std::string> listedModels(
    const ListedResponse &response);

}  // namespace lazycode::schema::provider_openai_subscription
