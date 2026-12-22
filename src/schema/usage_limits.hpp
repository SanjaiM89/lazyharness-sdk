#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/provider.hpp"

namespace lazycode::schema::usage_limits {

// One window of the OpenCode Go allowance.
struct Meter {
  // How much of the window's allowance is used, 0 to 100.
  double percent = 0;
  // Go refuses requests until the window resets.
  bool limited = false;
  // Milliseconds since the Unix epoch.
  double resetsAt = 0;

  bool operator==(const Meter &) const = default;
};

// The OpenCode Go allowance of a workspace the member subscribes to Go in.
struct Go {
  Meter rolling;
  Meter weekly;
  Meter monthly;

  bool operator==(const Go &) const = default;
};

// A model a budget covers, by the IDs OpenCode knows it by.
struct BudgetModel {
  provider::ID providerID;
  model::ID modelID;
  std::string name;
  // What a per-model budget's member has spent on this model this month.
  std::optional<money::USD> spent;

  bool operator==(const BudgetModel &) const = default;
};

// A monthly spend limit the OpenCode Console workspace sets on the member.
struct Budget {
  std::string id;
  money::USD limit = 0;
  // The member's spend this month, or the pooled spend of a combined budget;
  // per model, the most on one model.
  money::USD spent = 0;
  // each limits every member separately; combined pools everyone's spend.
  bool combined = false;
  // model limits each model separately; set counts spend across the set.
  bool perModel = false;
  // models covers only the listed models; all covers every model and service.
  bool modelsOnly = false;
  std::vector<BudgetModel> models;
  // The vendors whose models the budget counts, by name.
  std::vector<std::string> vendors;
  // The input price per 1M tokens from which the budget counts a model.
  std::optional<money::USDPerMillionTokens> inputPriceAtLeast;
  // The budget counts models picked one by one, rather than by vendor or price.
  bool picked = false;
  // Everyone in the workspace pools spend against it.
  bool shared = false;
  double resetsAt = 0;

  bool operator==(const Budget &) const = default;
};

// The usage limits of the OpenCode Console workspace a location is signed in
// to.
struct Info {
  struct Workspace {
    std::string id;
    std::optional<std::string> name;
    // The member's usage page in OpenCode Console.
    std::string usageURL;

    bool operator==(const Workspace &) const = default;
  } workspace;
  std::optional<Go> go;
  std::vector<Budget> budgets;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::usage_limits

namespace lazycode::schema {

template <>
struct Codec<usage_limits::Meter> {
  static usage_limits::Meter decode(const Json &value);
  static Json encode(const usage_limits::Meter &value);
};

template <>
struct Codec<usage_limits::Go> {
  static usage_limits::Go decode(const Json &value);
  static Json encode(const usage_limits::Go &value);
};

template <>
struct Codec<usage_limits::BudgetModel> {
  static usage_limits::BudgetModel decode(const Json &value);
  static Json encode(const usage_limits::BudgetModel &value);
};

template <>
struct Codec<usage_limits::Budget> {
  static usage_limits::Budget decode(const Json &value);
  static Json encode(const usage_limits::Budget &value);
};

template <>
struct Codec<usage_limits::Info> {
  static usage_limits::Info decode(const Json &value);
  static Json encode(const usage_limits::Info &value);
};

}  // namespace lazycode::schema
