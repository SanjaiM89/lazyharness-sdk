#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/provider_configured.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::provider_configured;

namespace {

config::Entry entry(const Json &value) {
  const auto decoded = decode<config::Entry>(value);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

config::Entry directory(const std::string &path) { return entry({{"type", "directory"}, {"path", path}}); }

config::Entry document(const Json &info, const std::optional<std::string> &path = std::nullopt) {
  Json value = {{"type", "document"}, {"info", info}};
  if (path) value["path"] = *path;
  return entry(value);
}

}  // namespace

TEST_CASE("foldSettings deep-merges provider settings across config documents", "[provider-configured]") {
  const std::vector<config::Entry> entries = {
      directory("/project"),
      document({{"providers",
                 {{"example",
                   {{"settings",
                     {{"apiKey", "first"},
                      {"baseURL", "https://one"},
                      {"timeout", false},
                      {"nested", {{"a", 1}, {"b", 2}}}}}}}}}}),
      document({{"providers", {{"other", {{"settings", {{"apiKey", "other"}}}}}}}}),
      document(Json::object()),
      document({{"providers", {{"example", {{"name", "No settings"}}}}}}),
      document({{"providers",
                 {{"example",
                   {{"settings", {{"apiKey", "second"}, {"nested", {{"b", 3}, {"c", 4}}}}}}}}}}),
  };

  const auto initial = decode<provider::Settings>(Json{{"apiKey", "initial"},
                                                       {"nested", {{"a", 0}}},
                                                       {"onlyInitial", true}});
  REQUIRE(initial.hasValue());
  const auto folded = foldSettings(entries, "example", initial.value());
  REQUIRE(folded.has_value());
  const Json encoded = encodeValue(*folded);
  CHECK(encoded["apiKey"] == "second");
  CHECK(encoded["baseURL"] == "https://one");
  CHECK(encoded["timeout"] == false);
  CHECK(encoded["nested"] == Json({{"a", 1}, {"b", 3}, {"c", 4}}));
  CHECK(encoded["onlyInitial"] == true);
  CHECK(folded->timeout.has_value());
  CHECK(std::holds_alternative<bool>(*folded->timeout));

  const auto fresh = foldSettings(entries, "example");
  REQUIRE(fresh.has_value());
  const Json freshEncoded = encodeValue(*fresh);
  CHECK(freshEncoded == Json({{"apiKey", "second"},
                              {"baseURL", "https://one"},
                              {"timeout", false},
                              {"nested", {{"a", 1}, {"b", 3}, {"c", 4}}}}));

  CHECK_FALSE(foldSettings(entries, "missing").has_value());
  const auto untouched = foldSettings({directory("/empty")}, "example", initial.value());
  REQUIRE(untouched.has_value());
  CHECK(encodeValue(*untouched) == encodeValue(initial.value()));
}

TEST_CASE("configuredAPIKey returns only a non-empty string apiKey", "[provider-configured]") {
  CHECK_FALSE(configuredAPIKey(std::nullopt).has_value());

  const auto decodeSettings = [](const Json &value) {
    const auto decoded = decode<provider::Settings>(value);
    REQUIRE(decoded.hasValue());
    return decoded.value();
  };

  CHECK(configuredAPIKey(decodeSettings(Json::object())) == std::nullopt);
  CHECK(configuredAPIKey(decodeSettings({{"apiKey", ""}})) == std::nullopt);
  CHECK(configuredAPIKey(decodeSettings({{"apiKey", 1}})) == std::nullopt);
  CHECK(configuredAPIKey(decodeSettings({{"apiKey", nullptr}})) == std::nullopt);
  CHECK(configuredAPIKey(decodeSettings({{"apiKey", true}})) == std::nullopt);
  CHECK(configuredAPIKey(decodeSettings({{"apiKey", "secret"}})) == std::optional<std::string>("secret"));
}

TEST_CASE("foldProvider combines headers, env and the fields of the last document", "[provider-configured]") {
  const std::vector<config::Entry> entries = {
      entry({{"type", "directory"}, {"path", "/project"}}),
      document({{"providers",
                 {{"example",
                   {{"canonical", "canonical-one"},
                    {"settings", {{"apiKey", "one"}, {"nested", {{"a", 1}}}}},
                    {"headers", {{"X-Test", "1"}, {"Authorization", "Bearer one"}}},
                    {"env", Json::array({"A", "B"})},
                    {"discovery", {{"format", "openai"}, {"path", "/v1/models"}}},
                    {"identity", "identity-one"},
                    {"package", "native-one"}}}}}},
               "/project/opencode.json"),
      document({{"providers",
                 {{"other", {{"canonical", "other"}, {"env", Json::array({"OTHER"})}}}}}}),
      document({{"providers",
                 {{"example",
                   {{"settings", {{"nested", {{"b", 2}}}}},
                    {"headers", {{"x-test", "2"}, {"Extra", "2"}}},
                    {"env", Json::array({"C"})},
                    {"identity", ""}}}}}}),
      document({{"providers",
                 {{"example",
                   {{"canonical", "canonical-three"},
                    {"discovery", {{"format", "litellm"}}},
                    {"identity", "identity-three"},
                    {"package", "native-three"}}}}}}),
  };

  const FoldedProvider folded = foldProvider(entries, "example");
  REQUIRE(folded.settings.has_value());
  CHECK(configuredAPIKey(folded.settings) == std::optional<std::string>("one"));
  CHECK(encodeValue(*folded.settings)["nested"] == Json({{"a", 1}, {"b", 2}}));

  const std::map<std::string, std::string> expectedHeaders = {
      {"Authorization", "Bearer one"},
      {"Extra", "2"},
      {"x-test", "2"},
  };
  REQUIRE(folded.headers.has_value());
  CHECK(*folded.headers == expectedHeaders);
  CHECK(folded.env == std::vector<std::string>{"A", "B", "C"});
  CHECK(folded.canonical == std::optional<provider::ID>("canonical-three"));
  REQUIRE(folded.discovery.has_value());
  CHECK(folded.discovery->format == config::provider::DiscoveryFormat::litellm);
  CHECK_FALSE(folded.discovery->path.has_value());
  CHECK(folded.identity == std::optional<std::string>("identity-three"));
  CHECK(folded.package == std::optional<std::string>("native-three"));
}

TEST_CASE("foldProvider defaults to empty values without matching provider documents", "[provider-configured]") {
  const std::vector<config::Entry> entries = {
      entry({{"type", "directory"}, {"path", "/project"}}),
      document(Json::object()),
      document({{"providers", {{"other", {{"headers", {{"X-Other", "1"}}}}}}}}),
      document({{"providers", {{"example", {{"identity", ""}}}}}}),
  };

  const FoldedProvider folded = foldProvider(entries, "example");
  CHECK_FALSE(folded.settings.has_value());
  CHECK_FALSE(folded.headers.has_value());
  CHECK(folded.env.empty());
  CHECK_FALSE(folded.canonical.has_value());
  CHECK_FALSE(folded.discovery.has_value());
  CHECK_FALSE(folded.identity.has_value());
  CHECK_FALSE(folded.package.has_value());

  const FoldedProvider missing = foldProvider(entries, "missing");
  CHECK_FALSE(missing.settings.has_value());
  CHECK_FALSE(missing.headers.has_value());
  CHECK(missing.env.empty());
  CHECK_FALSE(missing.canonical.has_value());
  CHECK_FALSE(missing.discovery.has_value());
  CHECK_FALSE(missing.identity.has_value());
  CHECK_FALSE(missing.package.has_value());
}
