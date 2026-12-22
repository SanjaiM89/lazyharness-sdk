#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/go_models.hpp"

using lazycode::util::firstAllowedGoModel;
using lazycode::util::GoModelRef;

namespace {

struct Model {
  std::string providerID;
  std::string modelID;
  std::optional<std::string> status;

  bool operator==(const Model &) const = default;
};

GoModelRef ref(const Model &item) { return {item.providerID, item.modelID, item.status}; }

}  // namespace

TEST_CASE("skips a model that needs Global regions and returns the next Go model", "[go-models]") {
  const std::vector<Model> models = {
      {"opencode-go", "deepseek-v4-pro", std::nullopt},
      {"opencode", "big-pickle", std::nullopt},
      {"opencode-go", "kimi-k3", std::nullopt},
  };
  REQUIRE(firstAllowedGoModel(models, ref) == std::optional<Model>(models[2]));
}

TEST_CASE("skips deprecated models", "[go-models]") {
  const std::vector<Model> models = {
      {"opencode-go", "old-go", std::string("deprecated")},
      {"opencode-go", "new-go", std::string("active")},
  };
  REQUIRE(firstAllowedGoModel(models, ref) == std::optional<Model>(models[1]));
}

TEST_CASE("returns nothing when every Go model needs Global regions", "[go-models]") {
  const std::vector<Model> models = {
      {"opencode-go", "deepseek-v4-pro", std::nullopt},
      {"opencode-go", "deepseek-v4-flash", std::nullopt},
      {"opencode", "big-pickle", std::nullopt},
  };
  REQUIRE_FALSE(firstAllowedGoModel(models, ref).has_value());
  REQUIRE_FALSE(firstAllowedGoModel(std::vector<Model>{{"anthropic", "claude-sonnet-5", std::nullopt}}, ref).has_value());
}
