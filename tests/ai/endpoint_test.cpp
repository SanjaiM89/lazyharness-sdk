#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <map>
#include <optional>
#include <string>

#include "ai/generation.hpp"
#include "ai/route/endpoint.hpp"

using namespace lazycode::ai::route::endpoint;
using lazycode::schema::Json;

namespace {

EndpointInput<Json, Json> input() { return EndpointInput<Json, Json>{Json::object(), Json::object()}; }

std::string escapePath(const std::string &value) {
  std::string out;
  static const char *hex = "0123456789ABCDEF";
  for (const unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
    else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

}  // namespace

TEST_CASE("appends a static path to the model's baseURL", "[endpoint]") {
  const auto definition = path<Json>("/chat", BaseURL(std::string("https://api.example.test/v1/")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://api.example.test/v1/chat");
}

TEST_CASE("endpoint query params are appended to the rendered URL", "[endpoint]") {
  const auto definition = path<Json>("/chat?alt=sse", BaseURL(std::string("https://custom.example.test/root/")),
                                     {{"api-version", std::string("2026-01-01")}, {"alt", std::string("json")}});
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://custom.example.test/root/chat?alt=json&api-version=2026-01-01");
}

TEST_CASE("path may be a function of the validated body", "[endpoint]") {
  using Body = std::map<std::string, std::string>;
  const auto definition = path<Body>(
      EndpointPart<Body, Json>(std::function<std::string(const EndpointInput<Body, Json> &)>(
          [](const EndpointInput<Body, Json> &in) { return "/model/" + escapePath(in.body.at("modelId")) + "/converse-stream"; })),
      BaseURL(std::string("https://bedrock-runtime.us-east-1.amazonaws.com")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), EndpointInput<Body, Json>{Json::object(), {{"modelId", "us.amazon.nova-micro-v1:0"}}});
  REQUIRE(url.hasValue());
  REQUIRE(url.value().toString() == "https://bedrock-runtime.us-east-1.amazonaws.com/model/us.amazon.nova-micro-v1%3A0/converse-stream");
}

TEST_CASE("a base URL or poll duration that does not parse fails as an invalid request, not a defect",
          "[endpoint]") {
  const auto definition = path<Json>("/chat", BaseURL(std::string("api.example.test/v1")));
  const auto resolved = resolve(definition);
  REQUIRE(resolved.hasValue());
  const auto url = render(resolved.value(), input());
  REQUIRE_FALSE(url.hasValue());
  REQUIRE(std::string(lazycode::ai::schema::tag(url.error().reason)) == "InvalidRequest");
  lazycode::ai::generation::AwaitOptions poll;
  poll.poll = lazycode::ai::generation::Poll{.timeout = lazycode::ai::generation::Time(std::string("soon"))};
  const auto parsed = lazycode::ai::generation::polling(poll);
  REQUIRE_FALSE(parsed.hasValue());
  REQUIRE(std::string(lazycode::ai::schema::tag(parsed.error().reason)) == "InvalidRequest");
}

