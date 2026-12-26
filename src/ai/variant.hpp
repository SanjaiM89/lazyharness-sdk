#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "schema/config/provider.hpp"
#include "schema/model.hpp"

namespace lazycode::ai::variant {

struct Support {
  enum class Type { effort, toggle, budget_tokens };

  Type type = Type::effort;
  std::optional<std::vector<std::string>> values;
  std::optional<int64_t> min;
  std::optional<int64_t> max;

  bool operator==(const Support &) const = default;
};

// Reasoning controls in models.dev v2's shape, where `default` is the
// provider default rather than a variant.
std::vector<Support> supports(const ::lazycode::schema::config::provider::Reasoning &reasoning);

// Spells the variants for a model's protocol. When supports is omitted it
// defaults to a single effort control.
std::vector<::lazycode::schema::model::Variant> resolve(const ::lazycode::schema::model::Info &model,
                                            const std::vector<Support> &supports);

inline std::vector<::lazycode::schema::model::Variant> resolve(const ::lazycode::schema::model::Info &model) {
  return resolve(model, {Support{.type = Support::Type::effort}});
}

// The persistent Responses reasoning variant.
::lazycode::schema::model::Variant persistent();

}  // namespace lazycode::ai::variant
