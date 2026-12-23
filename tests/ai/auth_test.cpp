#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>

#include "ai/route/auth.hpp"
#include "ai/secret.hpp"
#include "schema/codec.hpp"

namespace {

namespace Auth = lazycode::ai::route::auth;
using lazycode::ai::Secret;
using lazycode::schema::Json;

Auth::AuthInput requestInput() {
  Auth::AuthInput input;
  input.method = "POST";
  input.url = "https://example.test/v1/chat";
  input.body = "{}";
  input.headers = lazycode::ai::Headers(std::map<std::string, std::string>{{"x-existing", "yes"}});
  return input;
}

// The upstream tests provide a ConfigProvider per case; the port reads the
// process environment, so each case sets exactly the variables it wants.
void environment(const std::map<std::string, std::optional<std::string>> &values) {
  for (const auto &[name, value] : values) {
    if (value) {
      ::setenv(name.c_str(), value->c_str(), 1);
    } else {
      ::unsetenv(name.c_str());
    }
  }
}

}  // namespace

TEST_CASE("a secret prints as <redacted> and only Secret.value reads it", "[auth]") {
  const Secret secret = Secret::make("sk-fixture");
  std::ostringstream printed;
  printed << secret;
  REQUIRE(printed.str() == "<redacted>");
  REQUIRE(secret.toString() == "<redacted>");
  REQUIRE(Json{{"secret", secret.toJSON()}}.dump() == R"({"secret":"<redacted>"})");
  REQUIRE(Secret::value(secret) == "sk-fixture");
}

TEST_CASE("renders a config credential as bearer auth", "[auth]") {
  environment({{"OPENAI_API_KEY", std::string("sk-test")}});
  const auto headers = Auth::toEffect(Auth::config("OPENAI_API_KEY").bearer())(requestInput());
  environment({{"OPENAI_API_KEY", std::nullopt}});
  REQUIRE(headers);
  REQUIRE(headers.value().get("authorization") == std::optional<std::string>("Bearer sk-test"));
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("falls back between credential sources before rendering", "[auth]") {
  environment({{"PRIMARY_KEY", std::nullopt}});
  const auto definition = Auth::header("x-api-key")(
      Auth::config("PRIMARY_KEY").orElse(Auth::optional(std::string("fallback-key"))));
  const auto headers = Auth::toEffect(definition)(requestInput());
  REQUIRE(headers);
  REQUIRE(headers.value().get("x-api-key") == std::optional<std::string>("fallback-key"));
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("composes header auth in sequence", "[auth]") {
  const auto headers = Auth::toEffect(Auth::header("x-tenant-id", std::string("tenant-1"))
                                          .andThen(Auth::bearer(std::string("gateway-token"))))(
      requestInput());
  REQUIRE(headers);
  REQUIRE(headers.value().get("x-tenant-id") == std::optional<std::string>("tenant-1"));
  REQUIRE(headers.value().get("authorization") == std::optional<std::string>("Bearer gateway-token"));
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("renders a direct secret as a custom header", "[auth]") {
  const auto headers = Auth::toEffect(Auth::header("api-key", std::string("direct-key")))(requestInput());
  REQUIRE(headers);
  REQUIRE(headers.value().get("api-key") == std::optional<std::string>("direct-key"));
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("falls back between full auth values", "[auth]") {
  environment({{"OPENAI_API_KEY", std::nullopt}});
  const auto headers = Auth::toEffect(
      Auth::config("OPENAI_API_KEY").bearer().orElse(Auth::bearer(std::string("supplied"))))(requestInput());
  REQUIRE(headers);
  REQUIRE(headers.value().get("authorization") == std::optional<std::string>("Bearer supplied"));
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("reports a missing config credential as Authentication naming the variable", "[auth]") {
  environment({{"OPENAI_API_KEY", std::nullopt}});
  const auto error = Auth::toEffect(Auth::config("OPENAI_API_KEY").bearer())(requestInput());
  REQUIRE_FALSE(error);
  REQUIRE(lazycode::ai::schema::tag(error.error().reason) == "Authentication");
  REQUIRE(error.error().message().find("OPENAI_API_KEY is not set") != std::string::npos);
}

TEST_CASE("can intentionally leave auth untouched", "[auth]") {
  const auto headers = Auth::toEffect(Auth::none())(requestInput());
  REQUIRE(headers);
  REQUIRE(!headers.value().get("authorization").has_value());
  REQUIRE(headers.value().get("x-existing") == std::optional<std::string>("yes"));
}

TEST_CASE("defaults Authorization header prefix to Bearer regardless of casing", "[auth]") {
  const auto apiKey = Auth::apiKey({"MY_KEY"}, "Authorization");
  REQUIRE(apiKey.prefix == "Bearer ");
  REQUIRE(Auth::apiKey({"MY_KEY"}, "Authorization", "").prefix == "");

  const auto headers =
      Auth::toEffect(Auth::fromAuthentication(Auth::Authentication(apiKey), std::string("sk-test")))(requestInput());
  REQUIRE(headers);
  REQUIRE(headers.value().get("authorization") == std::optional<std::string>("Bearer sk-test"));
}
