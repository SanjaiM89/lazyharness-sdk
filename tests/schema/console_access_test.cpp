#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/console_access.hpp"
#include "schema/credential.hpp"
#include "schema/usage_limits.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::console_access;

namespace {

credential::Key keyWith(std::optional<credential::Metadata> metadata = std::nullopt) {
  return credential::Key{.key = "primary-key", .metadata = std::move(metadata)};
}

credential::OAuth oauthWith(std::optional<credential::Metadata> metadata = std::nullopt) {
  return credential::OAuth{
      .methodID = "device", .refresh = "refresh", .access = "console-access", .expires = 100, .metadata = std::move(metadata)};
}

}  // namespace

TEST_CASE("console access resolves the credential server and rewrites the retired host", "[console-access]") {
  CHECK(defaultServer == "https://opencode.ai/console");
  CHECK(server(credential::Value{keyWith()}) == "https://opencode.ai/console");
  CHECK(server(credential::Value{oauthWith(credential::Metadata{{"server", Json(42)}})}) ==
        "https://opencode.ai/console");
  CHECK(server(credential::Value{keyWith(credential::Metadata{{"server", "https://dev.opencode.ai/console"}})}) ==
        "https://dev.opencode.ai/console");
  CHECK(server(credential::Value{credential::External{.methodID = "external"}}) == "https://opencode.ai/console");

  const auto withServer = [](const std::string &configured) {
    return server(credential::Value{keyWith(credential::Metadata{{"server", configured}})});
  };
  CHECK(withServer("https://console.opencode.ai") == "https://opencode.ai/console");
  CHECK(withServer("https://console.opencode.ai/") == "https://opencode.ai/console/");
  CHECK(withServer("https://console.opencode.ai/api/policies") == "https://opencode.ai/console/api/policies");
  CHECK(withServer("https://console.opencode.ai?next=/") == "https://console.opencode.ai?next=/");
  CHECK(withServer("https://console.opencode.ai.example/path") == "https://console.opencode.ai.example/path");
  CHECK(withServer("https://dev.console.example/v1") == "https://dev.console.example/v1");
}

TEST_CASE("console access authenticates keys and oauth credentials with the chosen workspace", "[console-access]") {
  CHECK(headers(keyWith()) == std::map<std::string, std::string>{{"authorization", "Bearer primary-key"}});
  CHECK(headers(oauthWith()) == std::map<std::string, std::string>{{"authorization", "Bearer console-access"}});

  const credential::Metadata metadata{{"orgID", "wrk_anomaly"}, {"orgName", "Anomaly"}};
  CHECK(headers(keyWith(metadata)) ==
        std::map<std::string, std::string>{{"authorization", "Bearer primary-key"}, {"x-org-id", "wrk_anomaly"}});
  CHECK(headers(oauthWith(metadata)) ==
        std::map<std::string, std::string>{{"authorization", "Bearer console-access"},
                                            {"x-org-id", "wrk_anomaly"}});
  CHECK(headers(keyWith(credential::Metadata{{"orgID", Json(7)}})) ==
        std::map<std::string, std::string>{{"authorization", "Bearer primary-key"}});
}

TEST_CASE("console access builds GET, byte and JSON requests", "[console-access]") {
  const Request get = buildRequest(RequestInput{
      .url = "https://opencode.ai/console/api/policies/current-budgets",
      .headers = {{"authorization", "Bearer console-access"}, {"x-org-id", "wrk_anomaly"}},
  });
  CHECK(get.method == "GET");
  CHECK(get.url == "https://opencode.ai/console/api/policies/current-budgets");
  CHECK(get.headers == std::map<std::string, std::string>{{"accept", "application/json"},
                                                           {"authorization", "Bearer console-access"},
                                                           {"x-org-id", "wrk_anomaly"}});
  CHECK_FALSE(get.body.has_value());

  const std::vector<uint8_t> upload{0x01, 0x02, 0xff};
  const Request bytes = buildRequest(RequestInput{
      .url = "https://opencode.ai/console/upload",
      .headers = {{"content-type", "text/plain"}},
      .method = "POST",
      .body = std::variant<std::vector<uint8_t>, Json>(upload),
  });
  CHECK(bytes.method == "POST");
  CHECK(bytes.headers ==
        std::map<std::string, std::string>{{"accept", "application/json"}, {"content-type", "application/octet-stream"}});
  REQUIRE(bytes.body.has_value());
  CHECK(std::get<std::vector<uint8_t>>(*bytes.body) == upload);

  const Request json = buildRequest(RequestInput{
      .url = "https://opencode.ai/console/api/keys",
      .headers = {{"accept", "text/plain"}, {"content-type", "text/plain"}},
      .method = "PATCH",
      .body = std::variant<std::vector<uint8_t>, Json>(Json{{"name", "laptop"}}),
  });
  CHECK(json.method == "PATCH");
  CHECK(json.headers ==
        std::map<std::string, std::string>{{"accept", "text/plain"}, {"content-type", "application/json"}});
  REQUIRE(json.body.has_value());
  CHECK(std::get<Json>(*json.body) == Json{{"name", "laptop"}});
}

TEST_CASE("console access reads readable refusals", "[console-access]") {
  REQUIRE(problem(R"({"message":"denied","ref":"err_123"})").has_value());
  CHECK(*problem(R"({"message":"denied","ref":"err_123"})") ==
        Json{{"message", "denied"}, {"ref", "err_123"}});
  CHECK_FALSE(problem("not json").has_value());
  CHECK_FALSE(problem("").has_value());

  const Json limits = Json::array({Json{{"id", "rule_astra"},
                                        {"limit", 20},
                                        {"spent", 15},
                                        {"scope", "each"},
                                        {"per", "model"},
                                        {"coverage", "models"},
                                        {"models", Json::array()},
                                        {"vendors", Json::array()},
                                        {"picked", false},
                                        {"shared", false},
                                        {"resetsAt", 1793491200000.0}}});
  const auto budgets = problem<std::vector<usage_limits::Budget>>(limits.dump());
  REQUIRE(budgets.has_value());
  REQUIRE(budgets->size() == 1);
  CHECK((*budgets)[0].id == "rule_astra");
  CHECK((*budgets)[0].limit == 20);
  CHECK((*budgets)[0].spent == 15);
  CHECK_FALSE((*budgets)[0].combined);
  CHECK((*budgets)[0].perModel);
  CHECK((*budgets)[0].modelsOnly);
  CHECK_FALSE(problem<std::vector<usage_limits::Budget>>(R"({"message":"no"})").has_value());
}
