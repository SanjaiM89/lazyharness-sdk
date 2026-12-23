#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "ai/route/endpoint.hpp"

using namespace lazycode::ai::route::endpoint;
using lazycode::schema::Json;

namespace {

EndpointInput<Json, Json> input() { return EndpointInput<Json, Json>{Json::object(), Json::object()}; }

}  // namespace

TEST_CASE("Endpoint appends a static path to the model's baseURL", "[endpoint]") {
  const auto definition = path<Json>("/chat", BaseURL(std::string("https://api.example.test/v1/")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://api.example.test/v1/chat");
}

TEST_CASE("Endpoint query params are appended to the rendered URL", "[endpoint]") {
  const auto definition = path<Json>("/chat?alt=sse", BaseURL(std::string("https://custom.example.test/root/")),
                                     {{"api-version", std::string("2026-01-01")}, {"alt", std::string("json")}});
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://custom.example.test/root/chat?alt=json&api-version=2026-01-01");
}

TEST_CASE("Endpoint path may be a function of the body", "[endpoint]") {
  using Body = std::map<std::string, std::string>;
  const auto definition = path<Body>(
      EndpointPart<Body, Json>(std::function<std::string(const EndpointInput<Body, Json> &)>(
          [](const EndpointInput<Body, Json> &in) { return "/model/" + in.body.at("modelId") + "/converse-stream"; })),
      BaseURL(std::string("https://bedrock-runtime.us-east-1.amazonaws.com")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), EndpointInput<Body, Json>{Json::object(), {{"modelId", "nova"}}});
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://bedrock-runtime.us-east-1.amazonaws.com/model/nova/converse-stream");
}

TEST_CASE("Endpoint rejects a URL that does not parse as an invalid request", "[endpoint]") {
  const auto definition = path<Json>("/chat", BaseURL(std::string("api.example.test/v1")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE_FALSE(url.hasValue());
  REQUIRE(std::string(lazycode::ai::schema::tag(url.error().reason)) == "InvalidRequest");
}

