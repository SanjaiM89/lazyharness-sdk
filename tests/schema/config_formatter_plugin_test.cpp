#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config_formatter_plugin.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_formatter_plugin;

namespace {

config::Entry entry(const Json &value) {
  const auto decoded = decode<config::Entry>(value);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

config::Entry directory(const std::string &path) { return entry({{"type", "directory"}, {"path", path}}); }

config::Entry document(const Json &info) { return entry({{"type", "document"}, {"info", info}}); }

using Entries = std::map<std::string, config::formatter::Entry>;

}  // namespace

TEST_CASE("formatter config resolve merges formatters and their environments across documents",
          "[config-formatter-plugin]") {
  const std::vector<config::Entry> entries = {
      directory("/project"),
      document(Json::object()),
      document({{"formatter", {{"prettier", {{"command", Json::array({"prettier", "--write"})}, {"extensions", Json::array({".ts"})}, {"environment", {{"A", "1"}, {"B", "1"}}}}}}}}),
      document({{"formatter", {{"prettier", {{"disabled", true}, {"environment", {{"B", "2"}, {"C", "3"}}}}}, {"biome", {{"extensions", Json::array({".js"})}}}}}}),
  };

  const auto resolved = resolve(entries);
  REQUIRE(resolved.has_value());
  REQUIRE(std::holds_alternative<Entries>(*resolved));
  const Entries &formatters = std::get<Entries>(*resolved);
  REQUIRE(formatters.size() == 2);

  const config::formatter::Entry &prettier = formatters.at("prettier");
  CHECK(prettier.disabled == std::optional<bool>(true));
  CHECK(prettier.command == std::optional<std::vector<std::string>>({"prettier", "--write"}));
  CHECK(prettier.extensions == std::optional<std::vector<std::string>>({".ts"}));
  CHECK(prettier.environment == std::optional<std::map<std::string, std::string>>(
                                    {{"A", "1"}, {"B", "2"}, {"C", "3"}}));

  const config::formatter::Entry &biome = formatters.at("biome");
  CHECK_FALSE(biome.disabled.has_value());
  CHECK_FALSE(biome.command.has_value());
  CHECK(biome.extensions == std::optional<std::vector<std::string>>({".js"}));
  CHECK(biome.environment == std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{}));
}

TEST_CASE("formatter config resolve treats booleans as resets and later objects as fresh merges",
          "[config-formatter-plugin]") {
  const std::vector<config::Entry> entries = {
      document({{"formatter", {{"prettier", {{"command", Json::array({"one"})}}}}}}),
      document({{"formatter", false}}),
      document({{"formatter", {{"prettier", {{"extensions", Json::array({".md"})}}}}}}),
      document({{"formatter", true}}),
      document(Json::object()),
      directory("/other"),
  };

  const auto resolved = resolve(entries);
  REQUIRE(resolved.has_value());
  REQUIRE(std::holds_alternative<bool>(*resolved));
  CHECK(std::get<bool>(*resolved) == true);

  const std::vector<config::Entry> resetEntries = {
      document({{"formatter", {{"prettier", {{"command", Json::array({"one"})}}}}}}),
      document({{"formatter", false}}),
      document({{"formatter", {{"prettier", {{"extensions", Json::array({".md"})}}}}}}),
  };
  const auto reset = resolve(resetEntries);
  REQUIRE(reset.has_value());
  REQUIRE(std::holds_alternative<Entries>(*reset));
  const Entries &formatters = std::get<Entries>(*reset);
  REQUIRE(formatters.size() == 1);
  CHECK_FALSE(formatters.at("prettier").command.has_value());
  CHECK(formatters.at("prettier").extensions == std::optional<std::vector<std::string>>({".md"}));
}

TEST_CASE("formatter config resolve returns empty when no document configures formatters",
          "[config-formatter-plugin]") {
  const std::vector<config::Entry> entries = {
      directory("/project"),
      document(Json::object()),
  };
  CHECK_FALSE(resolve(entries).has_value());
  CHECK_FALSE(resolve({}).has_value());

  const auto emptyObject = resolve({document({{"formatter", Json::object()}})});
  REQUIRE(emptyObject.has_value());
  REQUIRE(std::holds_alternative<Entries>(*emptyObject));
  CHECK(std::get<Entries>(*emptyObject).empty());
}
