#include <catch2/catch_test_macros.hpp>

#include <future>
#include <optional>
#include <string>
#include <vector>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include "platform/http_client.hpp"
#include "support/http_test_server.hpp"
#include "util/otlp.hpp"

TEST_CASE("exports a span through the configured OTLP trace endpoint", "[otlp]") {
  asio::io_context context;
  std::vector<nlohmann::json> requests;
  std::vector<std::string> headers;
  std::vector<std::string> paths;
  TestServer server(context, [&](std::string raw) -> asio::awaitable<std::string> {
    const ParsedRequest request = parseRequest(raw);
    paths.push_back(request.target);
    headers.push_back(request.header("x-otel-test").value_or(""));
    requests.push_back(nlohmann::json::parse(request.body));
    co_return respond(200, "{}");
  });

  lazycode::platform::HttpClient client(context.get_executor());
  auto tracer = lazycode::util::otlp::tracer(
      client, {.endpoint = server.origin(), .headers = "x-otel-test=present"},
      {.client = "test", .version = "1.0.0", .channel = "local"});
  REQUIRE(tracer.has_value());

  auto future = asio::co_spawn(
      context, tracer->withSpan("otlp-smoke", []() -> asio::awaitable<void> { co_return; }),
      asio::use_future);
  context.run();
  const auto result = future.get();
  const std::string info = result.hasValue() ? std::string() : result.error();
  INFO(info);
  REQUIRE(result.hasValue());

  REQUIRE(requests.size() == 1);
  REQUIRE(paths == std::vector<std::string>{"/v1/traces"});
  REQUIRE(headers == std::vector<std::string>{"present"});
  const auto &resourceSpans = requests[0].at("resourceSpans").at(0);
  bool serviceName = false;
  for (const auto &attribute : resourceSpans.at("resource").at("attributes")) {
    if (attribute.at("key") == "service.name" && attribute.at("value").at("stringValue") == "opencode") {
      serviceName = true;
    }
  }
  REQUIRE(serviceName);
  REQUIRE(resourceSpans.at("scopeSpans").at(0).at("spans").at(0).at("name") == "otlp-smoke");
}

TEST_CASE("exports log records through the configured OTLP logs endpoint", "[otlp]") {
  asio::io_context context;
  std::vector<nlohmann::json> requests;
  std::vector<std::string> paths;
  TestServer server(context, [&](std::string raw) -> asio::awaitable<std::string> {
    const ParsedRequest request = parseRequest(raw);
    paths.push_back(request.target);
    requests.push_back(nlohmann::json::parse(request.body));
    co_return respond(200, "{}");
  });

  lazycode::platform::HttpClient client(context.get_executor());
  lazycode::util::logging::Record record;
  record.level = "WARN";
  record.message = "hello";
  auto sink = lazycode::util::otlp::otlpLogger(client, server.origin() + "/v1/logs",
                                               lazycode::util::otlp::resource(), {});
  sink(record);
  context.run();

  REQUIRE(paths == std::vector<std::string>{"/v1/logs"});
  const auto &logRecord = requests[0].at("resourceLogs").at(0).at("scopeLogs").at(0).at("logRecords").at(0);
  REQUIRE(logRecord.at("severityText") == "WARN");
  REQUIRE(logRecord.at("body").at("stringValue") == "hello");
}

TEST_CASE("no endpoint means no tracer", "[otlp]") {
  asio::io_context context;
  lazycode::platform::HttpClient client(context.get_executor());
  REQUIRE_FALSE(lazycode::util::otlp::tracer(client, {}).has_value());
}

TEST_CASE("parses exporter headers", "[otlp]") {
  const auto headers = lazycode::util::otlp::parseHeaders(std::optional<std::string>("a=1,b=x=y"));
  REQUIRE(headers == std::map<std::string, std::string>{{"a", "1"}, {"b", "x=y"}});
}
