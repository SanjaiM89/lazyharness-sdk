#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/provider_sap_ai_core.hpp"

using lazycode::schema::Json;
using namespace lazycode::schema::provider_sap_ai_core;

TEST_CASE("SAP AI Core service key resolution and factory options follow env precedence", "[provider-sap-ai-core]") {
  const auto fromOption = resolveServiceKey(std::nullopt, Json{{"serviceKey", "service-key"}});
  CHECK(fromOption.serviceKey == std::optional<std::string>{"service-key"});
  CHECK(fromOption.envAssignment == std::optional<std::string>{"service-key"});
  CHECK(factoryOptions(fromOption, std::optional<std::string>{"deployment"},
                       std::optional<std::string>{"resource-group"}) ==
        Json{{"deploymentId", "deployment"}, {"resourceGroup", "resource-group"}});

  const auto envWins = resolveServiceKey(std::optional<std::string>{"env-service-key"},
                                         Json{{"serviceKey", "option-service-key"}});
  CHECK(envWins.serviceKey == std::optional<std::string>{"env-service-key"});
  CHECK_FALSE(envWins.envAssignment.has_value());
  CHECK(factoryOptions(envWins, std::optional<std::string>{"deployment"},
                       std::optional<std::string>{"resource-group"}) ==
        Json{{"deploymentId", "deployment"}, {"resourceGroup", "resource-group"}});

  const auto noKey = resolveServiceKey(std::nullopt, Json{{"name", "sap-ai-core"}});
  CHECK_FALSE(noKey.serviceKey.has_value());
  CHECK_FALSE(noKey.envAssignment.has_value());
  CHECK(factoryOptions(noKey, std::optional<std::string>{"deployment"},
                       std::optional<std::string>{"resource-group"}) == Json::object());

  // Non-string serviceKey options are ignored.
  const auto nonString = resolveServiceKey(std::nullopt, Json{{"serviceKey", 7}});
  CHECK_FALSE(nonString.serviceKey.has_value());
  CHECK_FALSE(nonString.envAssignment.has_value());
  CHECK(factoryOptions(resolveServiceKey(std::nullopt, Json::array()), std::nullopt, std::nullopt) ==
        Json::object());

  // Nullish coalescing: an empty environment string still shadows the option,
  // and the falsy resolved key writes nothing and yields empty factory options.
  const auto emptyEnv = resolveServiceKey(std::optional<std::string>{""}, Json{{"serviceKey", "option"}});
  CHECK(emptyEnv.serviceKey == std::optional<std::string>{""});
  CHECK_FALSE(emptyEnv.envAssignment.has_value());
  CHECK(factoryOptions(emptyEnv, std::optional<std::string>{"deployment"},
                       std::optional<std::string>{"resource-group"}) == Json::object());

  // Empty option string resolves without assigning env or passing metadata options.
  const auto emptyOption = resolveServiceKey(std::nullopt, Json{{"serviceKey", ""}});
  CHECK(emptyOption.serviceKey == std::optional<std::string>{""});
  CHECK_FALSE(emptyOption.envAssignment.has_value());
  CHECK(factoryOptions(emptyOption, std::optional<std::string>{"deployment"}, std::nullopt) == Json::object());

  // Present empty deployment metadata values are kept as strings.
  const auto emptyMetadata = factoryOptions(fromOption, std::optional<std::string>{""}, std::nullopt);
  CHECK(emptyMetadata == Json{{"deploymentId", ""}});

  // Absent environment metadata keys are omitted.
  CHECK(factoryOptions(fromOption, std::nullopt, std::nullopt) == Json::object());
  CHECK(factoryOptions(fromOption, std::nullopt, std::optional<std::string>{"rg"}) ==
        Json{{"resourceGroup", "rg"}});
}
