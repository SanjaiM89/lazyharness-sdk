#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/route/executor.hpp"
#include "ai/route/executor_http.hpp"
#include "ai/route/send.hpp"
#include "ai/route/transport/http.hpp"
#include "platform/http_client.hpp"
#include "support/awaitable.hpp"
#include "support/http_test_server.hpp"
#include "util/js_text.hpp"

namespace {

namespace ais = lazycode::ai::schema;
namespace rex = lazycode::ai::route::executor;

std::chrono::system_clock::time_point at(std::time_t seconds) {
  return std::chrono::system_clock::from_time_t(seconds);
}

struct Executed {
  int status = 0;
  std::map<std::string, std::string> headers;
  std::string body;
  std::optional<ais::AIError> error;
};

// Runs one executor call and reads the whole response.
asio::awaitable<std::optional<Executed>> runExecute(rex::Execute execute, rex::HttpRequest request,
                                                    rex::HttpMiddleware middleware = {},
                                                    rex::ExecuteOptions options = {}) {
  Executed out;
  auto response = co_await execute(request, middleware, options);
  if (!response) {
    out.error = std::move(response).error();
    co_return out;
  }
  out.status = response->status;
  out.headers = response->headers;
  auto body = co_await response->text();
  if (!body) {
    out.error = std::move(body).error();
    co_return out;
  }
  out.body = std::move(body).value();
  co_return out;
}

}  // namespace

TEST_CASE("keeps the retry hint from milliseconds, seconds or an HTTP date", "[executor]") {
  const auto now = at(1798027200);  // 2026-12-23T12:00:00Z
  REQUIRE(rex::retryAfterMs({{"retry-after-ms", "1500"}}, now) == 1500);
  REQUIRE(rex::retryAfterMs({{"retry-after-ms", " 1500.4 "}}, now) == 1501);
  REQUIRE(rex::retryAfterMs({{"retry-after", "2"}}, now) == 2000);
  REQUIRE(rex::retryAfterMs({{"retry-after", " 2 "}}, now) == 2000);
  REQUIRE(rex::retryAfterMs({{"retry-after", "Wed, 23 Dec 2026 12:00:30 GMT"}}, now) == 30000);
  // A date in the past clamps to zero.
  REQUIRE(rex::retryAfterMs({{"retry-after", "Wed, 23 Dec 2026 11:59:00 GMT"}}, now) == 0);
  REQUIRE(rex::retryAfterMs({{"retry-after-ms", "-5"}}, now) == 0);
  // Milliseconds win over seconds.
  REQUIRE(rex::retryAfterMs({{"retry-after-ms", "10"}, {"retry-after", "5"}}, now) == 10);
  REQUIRE(!rex::retryAfterMs({{"retry-after", "soon"}}, now).has_value());
  REQUIRE(!rex::retryAfterMs({}, now).has_value());
}

TEST_CASE("reads OpenAI and Anthropic rate limit headers", "[executor]") {
  const auto details = rex::rateLimitDetails({
      {"x-ratelimit-limit-requests", "100"},
      {"x-ratelimit-remaining-requests", "99"},
      {"x-ratelimit-reset-requests", "1s"},
      {"anthropic-ratelimit-input-tokens-limit", "200000"},
      {"anthropic-ratelimit-input-tokens-remaining", "150000"},
      {"anthropic-ratelimit-input-tokens-reset", "2026-01-01T00:00:00Z"},
      {"unrelated", "x"},
  });
  REQUIRE(details.has_value());
  REQUIRE(details->limit->at("requests") == "100");
  REQUIRE(details->limit->at("input-tokens") == "200000");
  REQUIRE(details->remaining->at("requests") == "99");
  REQUIRE(details->remaining->at("input-tokens") == "150000");
  REQUIRE(details->reset->at("requests") == "1s");
  REQUIRE(details->reset->at("input-tokens") == "2026-01-01T00:00:00Z");
  REQUIRE(!rex::rateLimitDetails({{"unrelated", "x"}}).has_value());
}

TEST_CASE("targets the origin and path of a provider URL", "[executor]") {
  REQUIRE(rex::requestTarget("https://provider.test/v1/chat?api_key=secret&debug=1") ==
          "https://provider.test/v1/chat");
  REQUIRE(rex::requestTarget("https://provider.test") == "https://provider.test/");
  REQUIRE(rex::requestTarget("not a url?x=1#frag") == "not a url");
}

TEST_CASE("explains a failed response from its body", "[executor]") {
  rex::HttpRequest request;
  request.method = "POST";
  request.url = "https://provider.test/v1/chat?key=secret";

  REQUIRE(rex::providerMessage(request, 400, std::string(R"({"error":{"message":"model not found"}})")) ==
          "model not found");
  REQUIRE(rex::providerMessage(request, 502, std::string("<html>bad gateway</html>")) ==
          "Provider request failed with HTTP 502 (POST https://provider.test/v1/chat)");
  REQUIRE(rex::providerMessage(request, 400, std::string("short body")) ==
          "Provider request failed with HTTP 400: short body");
  const auto longMessage = rex::providerMessage(request, 400, std::string(3000, 'a'));
  REQUIRE(lazycode::util::jsLength(longMessage) ==
          std::string("Provider request failed with HTTP 400: ").size() + rex::MAX_BODY_CHARS + 1);

  rex::HttpRequest bare;
  REQUIRE(rex::providerMessage(bare, 500, std::nullopt) == "Provider request failed with HTTP 500");
}

TEST_CASE("classifies a failed response into an AI error with HTTP context", "[executor]") {
  const auto error = rex::httpFailure({
      .message = "Provider request failed with HTTP 429",
      .url = "https://provider.test/v1/chat",
      .status = 429,
      .responseHeaders =
          std::map<std::string, std::string>{{"retry-after", "2"}, {"x-ratelimit-limit-requests", "100"}},
      .responseBody = std::string(R"({"error":{"message":"Rate limit reached"}})"),
  });
  REQUIRE(ais::tag(error.reason) == "RateLimit");
  REQUIRE(ais::retryAfterMs(error.reason) == 2000);
  const auto &reason = std::get<ais::RateLimit>(error.reason);
  REQUIRE(reason.rateLimit.has_value());
  REQUIRE(reason.http.has_value());
  REQUIRE(reason.http->status == 429);
  REQUIRE(reason.http->url == "https://provider.test/v1/chat");

  // SDK data can name the code without replacing the response body.
  const auto dataError = rex::httpFailure({
      .message = "Request failed",
      .status = 400,
      .data = lazycode::schema::Json{{"error", {{"code", "authentication_error"}}}},
  });
  REQUIRE(ais::tag(dataError.reason) == "Authentication");
  REQUIRE(!ais::http(dataError.reason).has_value());
}

TEST_CASE("composes middleware outside in", "[executor]") {
  std::vector<std::string> order;
  const rex::HttpMiddleware outer = [&order](const rex::HttpRequest &,
                                             const rex::HttpHandler &handler) -> asio::awaitable<rex::HandlerResult> {
    order.push_back("outer-before");
    auto result = co_await handler(rex::HttpRequest{});
    order.push_back("outer-after");
    co_return result;
  };
  const rex::HttpMiddleware inner = [&order](const rex::HttpRequest &,
                                             const rex::HttpHandler &handler) -> asio::awaitable<rex::HandlerResult> {
    order.push_back("inner-before");
    auto result = co_await handler(rex::HttpRequest{});
    order.push_back("inner-after");
    co_return result;
  };
  const rex::HttpHandler terminal = [&order](const rex::HttpRequest &) -> asio::awaitable<rex::HandlerResult> {
    order.push_back("terminal");
    co_return rex::HandlerResult::ok(rex::HttpResponse{});
  };

  const auto composed = rex::composeMiddleware(outer, inner);
  REQUIRE(composed.has_value());
  const rex::HttpRequest request;
  const auto result = runAwaitable((*composed)(request, terminal));
  REQUIRE(result);
  REQUIRE(order == std::vector<std::string>{"outer-before", "inner-before", "terminal", "inner-after",
                                           "outer-after"});
  REQUIRE(rex::composeMiddleware(outer, std::nullopt).has_value());
  REQUIRE(!rex::composeMiddleware(std::nullopt, std::nullopt).has_value());
}

TEST_CASE("classifies a failed response from its body", "[executor]") {
  rex::HttpResponse response;
  response.request.url = "https://provider.test/v1/chat";
  response.status = 400;
  response.stream = lazycode::util::fromArray<std::string, ais::AIError>(
      {std::string(R"({"error":{"code":"context_length_exceeded","message":"too long"}})")});
  const auto error = runAwaitable(rex::failedResponse(response));
  REQUIRE(ais::tag(error.reason) == "ContextOverflow");
  REQUIRE(ais::message(error.reason) == "too long");
  REQUIRE(ais::fields(error.reason).body.has_value());
  REQUIRE(ais::http(error.reason).has_value());
  REQUIRE(ais::http(error.reason)->status == 400);
}

TEST_CASE("passes a successful response through and fails a bad one", "[executor]") {
  rex::HttpResponse good;
  good.status = 200;
  const auto passed = runAwaitable(rex::statusError(good));
  REQUIRE(passed);
  REQUIRE(passed.value().status == 200);

  rex::HttpResponse bad;
  bad.request.url = "https://provider.test/v1/chat";
  bad.status = 500;
  bad.stream = lazycode::util::fromArray<std::string, ais::AIError>({std::string("upstream exploded")});
  const auto failed = runAwaitable(rex::statusError(bad));
  REQUIRE(!failed);
  REQUIRE(ais::tag(failed.error().reason) == "Provider");
}

TEST_CASE("names an incomplete provider stream", "[executor]") {
  const auto error = rex::incompleteStreamError();
  REQUIRE(ais::tag(error.reason) == "Provider");
  REQUIRE(std::get<ais::Provider>(error.reason).problem == ais::ProviderProblem::incomplete_stream);
}

TEST_CASE("reads a response body as text", "[executor]") {
  rex::HttpResponse response;
  response.stream = lazycode::util::fromArray<std::string, ais::AIError>({"he", "llo"});
  const auto text = runAwaitable(response.text());
  REQUIRE(text);
  REQUIRE(text.value() == "hello");

  using Item = lazycode::util::Stream<std::string, ais::AIError>::Item;
  rex::HttpResponse failed;
  failed.stream = lazycode::util::Stream<std::string, ais::AIError>([]() -> asio::awaitable<Item> {
    ais::InvalidRequest reason;
    reason.message = "boom";
    co_return Item::err(ais::AIError{ais::AIErrorReason{reason}, std::nullopt});
  });
  const auto failure = runAwaitable(failed.text());
  REQUIRE(!failure);
  REQUIRE(ais::tag(failure.error().reason) == "InvalidRequest");
}

TEST_CASE("prepares a request body with an http overlay", "[executor]") {
  const auto encode = [](const lazycode::schema::Json &value) { return value.dump(); };
  using lazycode::ai::route::send::bodyWithOverlay;

  const auto plain = bodyWithOverlay(lazycode::schema::Json{{"a", 1}}, std::nullopt, encode);
  REQUIRE(plain);
  REQUIRE(plain.value().bodyText == R"({"a":1})");

  const auto overlaid = bodyWithOverlay(
      lazycode::schema::Json{{"a", 1}, {"nested", {{"x", 1}}}},
      lazycode::schema::Json{{"nested", {{"y", 2}}}, {"b", 3}}, encode);
  REQUIRE(overlaid);
  REQUIRE(overlaid.value().jsonBody ==
          lazycode::schema::Json{{"a", 1}, {"b", 3}, {"nested", {{"x", 1}, {"y", 2}}}});

  const auto rejected = bodyWithOverlay(lazycode::schema::Json("text"), lazycode::schema::Json{{"a", 1}}, encode);
  REQUIRE(!rejected);
  REQUIRE(ais::tag(rejected.error().reason) == "InvalidRequest");
}

namespace {
using Json = lazycode::schema::Json;
using Headers = lazycode::ai::Headers;
struct FakeRequest {
  std::optional<ais::RequestHttpOptions> http;
};
}  // namespace

TEST_CASE("prepares a JSON request from endpoint, auth and http options", "[executor]") {
  using lazycode::ai::route::auth::AuthInput;
  using lazycode::ai::route::auth::AuthResult;
  using lazycode::ai::route::auth::Definition;
  using lazycode::ai::route::endpoint::Resolved;
  using lazycode::ai::route::send::JsonPartsInput;
  using lazycode::ai::route::send::jsonParts;

  ais::RequestHttpOptions http;
  http.query = std::map<std::string, std::string>{{"debug", "1"}};
  http.headers = std::map<std::string, std::string>{{"x-app", "opencode"}};
  http.body = Json{{"b", 2}};
  FakeRequest request;
  request.http = http;

  Definition auth;
  auth.apply = [](const AuthInput &input) {
    Headers headers = input.headers;
    headers.set("authorization", "Bearer secret");
    return AuthResult::ok(std::move(headers));
  };

  JsonPartsInput<FakeRequest> input;
  input.body = Json{{"a", 1}};
  input.request = request;
  input.endpoint = Resolved<Json, FakeRequest>{.baseURL = "https://api.test/v1/", .path = std::string("/chat")};
  input.auth = auth;
  input.encodeBody = [](const Json &value) { return value.dump(); };
  input.headers = [](const FakeRequest &) { return std::map<std::string, std::string>{{"x-extra", "yes"}}; };

  const auto parts = jsonParts(input);
  REQUIRE(parts);
  REQUIRE(parts.value().url == "https://api.test/v1/chat?debug=1");
  REQUIRE(parts.value().jsonBody == Json{{"a", 1}, {"b", 2}});
  REQUIRE(parts.value().bodyText == Json{{"a", 1}, {"b", 2}}.dump());
  REQUIRE(parts.value().headers.get("authorization").value_or("") == "Bearer secret");
  REQUIRE(parts.value().headers.get("x-app").value_or("") == "opencode");
  REQUIRE(parts.value().headers.get("x-extra").value_or("") == "yes");
}

TEST_CASE("applies tls and timeout to the executor context", "[executor]") {
  rex::ExecuteOptions seen;
  int calls = 0;
  rex::Execute base = [&seen, &calls](const rex::HttpRequest &, const rex::HttpMiddleware &,
                                     const rex::ExecuteOptions &options)
      -> asio::awaitable<lazycode::Result<rex::HttpResponse, ais::AIError>> {
    seen = options;
    ++calls;
    co_return lazycode::Result<rex::HttpResponse, ais::AIError>::ok(rex::HttpResponse{});
  };

  ais::RequestHttpOptions http;
  http.tls = ais::ClientTls{};
  http.timeout = ais::RequestTimeout(ais::Milliseconds(5000));
  const auto applied = rex::executeWith(base, http);
  const auto result = runAwaitable(applied(rex::HttpRequest{}, rex::HttpMiddleware{}, rex::ExecuteOptions{}));
  REQUIRE(result);
  REQUIRE(calls == 1);
  REQUIRE(seen.tls.has_value());
  REQUIRE(seen.timeouts.has_value());
  REQUIRE(seen.timeouts->total == ais::Milliseconds(5000));

  // An invalid timeout fails every call with an InvalidRequest.
  ais::RequestHttpOptions invalid;
  invalid.timeout = ais::RequestTimeout(std::string("not a duration"));
  const auto failing = rex::executeWith(base, invalid);
  const auto failed = runAwaitable(failing(rex::HttpRequest{}, rex::HttpMiddleware{}, rex::ExecuteOptions{}));
  REQUIRE(!failed);
  REQUIRE(ais::tag(failed.error().reason) == "InvalidRequest");
}

TEST_CASE("prepares an executable JSON POST", "[executor]") {
  using lazycode::ai::route::send::JsonPartsInput;
  using lazycode::ai::route::send::prepareJson;
  ais::RequestHttpOptions http;
  http.headers = std::map<std::string, std::string>{{"content-type", "text/plain"}};
  FakeRequest request;
  request.http = http;
  JsonPartsInput<FakeRequest> input;
  input.body = Json{{"a", 1}};
  input.request = request;
  input.endpoint = lazycode::ai::route::endpoint::Resolved<Json, FakeRequest>{.baseURL = "https://api.test/v1/",
                                                                            .path = std::string("/chat")};
  input.auth = lazycode::ai::route::auth::Definition{
      .apply = [](const lazycode::ai::route::auth::AuthInput &authInput) {
        return lazycode::ai::route::auth::AuthResult::ok(authInput.headers);
      }};
  input.encodeBody = [](const Json &value) { return value.dump(); };

  const auto prepared = prepareJson(input);
  REQUIRE(prepared);
  REQUIRE(prepared.value().method == "POST");
  REQUIRE(prepared.value().url == "https://api.test/v1/chat");
  REQUIRE(prepared.value().headers.at("content-type") == "application/json");
  REQUIRE(prepared.value().body.value_or("") == Json{{"a", 1}}.dump());
}

TEST_CASE("prepares the HTTP transport with framing", "[executor]") {
  using lazycode::ai::route::send::JsonPartsInput;
  using lazycode::ai::route::transport::prepareHttpJson;
  FakeRequest request;
  JsonPartsInput<FakeRequest> input;
  input.body = Json{{"a", 1}};
  input.request = request;
  input.endpoint = lazycode::ai::route::endpoint::Resolved<Json, FakeRequest>{.baseURL = "https://api.test/v1/",
                                                                            .path = std::string("/chat")};
  input.auth = lazycode::ai::route::auth::Definition{
      .apply = [](const lazycode::ai::route::auth::AuthInput &authInput) {
        return lazycode::ai::route::auth::AuthResult::ok(authInput.headers);
      }};
  input.encodeBody = [](const Json &value) { return value.dump(); };

  const auto prepared = prepareHttpJson(input, lazycode::ai::route::framing::sse);
  REQUIRE(prepared);
  REQUIRE(prepared.value().request.url == "https://api.test/v1/chat");
  REQUIRE(prepared.value().request.method == "POST");
  REQUIRE(!prepared.value().middleware.has_value());
}

TEST_CASE("executes the HTTP transport through the executor", "[executor]") {
  using lazycode::ai::route::send::JsonPartsInput;
  using lazycode::ai::route::transport::executeHttpJson;
  using lazycode::ai::route::transport::prepareHttpJson;

  FakeRequest request;
  JsonPartsInput<FakeRequest> input;
  input.body = Json{{"a", 1}};
  input.request = request;
  input.endpoint = lazycode::ai::route::endpoint::Resolved<Json, FakeRequest>{.baseURL = "https://api.test/v1/",
                                                                            .path = std::string("/chat")};
  input.auth = lazycode::ai::route::auth::Definition{
      .apply = [](const lazycode::ai::route::auth::AuthInput &authInput) {
        return lazycode::ai::route::auth::AuthResult::ok(authInput.headers);
      }};
  input.encodeBody = [](const Json &value) { return value.dump(); };
  const auto prepared = prepareHttpJson(input, lazycode::ai::route::framing::sse);
  REQUIRE(prepared);

  rex::Interface http;
  http.execute = [](const rex::HttpRequest &sent, const rex::HttpMiddleware &,
                    const rex::ExecuteOptions &) -> asio::awaitable<lazycode::Result<rex::HttpResponse, ais::AIError>> {
    rex::HttpResponse response;
    response.request = sent;
    response.status = 200;
    response.stream = lazycode::util::fromArray<std::string, ais::AIError>({"data: {\"x\":1}\n\n"});
    co_return lazycode::Result<rex::HttpResponse, ais::AIError>::ok(std::move(response));
  };

  const auto execution = runAwaitable(executeHttpJson(prepared.value(), http));
  REQUIRE(execution);
  REQUIRE(execution.value().http.has_value());
  REQUIRE(execution.value().http->url == "https://api.test/v1/chat");
  const auto frames = runAwaitable(lazycode::util::runCollect(execution.value().frames));
  REQUIRE(frames);
  REQUIRE(frames.value() == std::vector<std::string>{"{\"x\":1}"});
}

TEST_CASE("sends a provider request and streams back the response", "[executor][http]") {
  asio::io_context context;
  TestServer server(context, [](std::string request) -> asio::awaitable<std::string> {
    const auto parsed = parseRequest(request);
    co_return respond(200, parsed.method + " " + parsed.target + " " + parsed.body,
                      {{"X-Trace", "abc"}});
  });
  lazycode::platform::HttpClient client(context.get_executor());
  rex::HttpRequest request;
  request.method = "POST";
  request.url = server.url("/v1/chat");
  request.body = "{\"a\":1}";
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(!result->error.has_value());
  REQUIRE(result->status == 200);
  REQUIRE(result->headers.at("x-trace") == "abc");
  REQUIRE(result->body == "POST /v1/chat {\"a\":1}");
}

TEST_CASE("applies middleware around the HTTP send", "[executor][http]") {
  asio::io_context context;
  TestServer server(context, [](std::string request) -> asio::awaitable<std::string> {
    const auto parsed = parseRequest(request);
    const auto added = parsed.header("x-added");
    co_return respond(200, added.value_or("missing"));
  });
  lazycode::platform::HttpClient client(context.get_executor());
  const rex::HttpMiddleware middleware =
      [](const rex::HttpRequest &request, const rex::HttpHandler &handler) -> asio::awaitable<rex::HandlerResult> {
    rex::HttpRequest forwarded = request;
    forwarded.headers["x-added"] = "yes";
    auto response = co_await handler(forwarded);
    if (response) response.value().headers["x-seen"] = "1";
    co_return response;
  };
  rex::HttpRequest request;
  request.url = server.url("/middle");
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request, middleware),
                              asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(!result->error.has_value());
  REQUIRE(result->body == "yes");
  REQUIRE(result->headers.at("x-seen") == "1");
}

TEST_CASE("classifies a failed status with its HTTP context", "[executor][http]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_return respond(429, R"({"error":{"message":"Rate limit reached"}})",
                      {{"Retry-After", "2"}, {"X-RateLimit-Limit-requests", "100"}});
  });
  lazycode::platform::HttpClient client(context.get_executor());
  rex::HttpRequest request;
  request.url = server.url("/limited");
  const std::string url = request.url;
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error.has_value());
  REQUIRE(ais::tag(result->error->reason) == "RateLimit");
  REQUIRE(ais::retryAfterMs(result->error->reason) == 2000);
  const auto http = ais::http(result->error->reason);
  REQUIRE(http.has_value());
  REQUIRE(http->status == 429);
  REQUIRE(http->url == url);
  REQUIRE(http->headers.at("retry-after") == "2");
}

TEST_CASE("a transport failure is a network error", "[executor][http]") {
  asio::io_context context;
  lazycode::platform::HttpClient client(context.get_executor());
  rex::HttpRequest request;
  request.url = "not a url";
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error.has_value());
  REQUIRE(ais::tag(result->error->reason) == "Network");
}

TEST_CASE("times out waiting for the response headers", "[executor][http]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_await delay(std::chrono::milliseconds(300));
    co_return respond(200, "late");
  });
  lazycode::platform::HttpClient client(context.get_executor());
  rex::HttpRequest request;
  request.url = server.url("/slow");
  rex::ExecuteOptions options;
  options.timeouts = ais::Timeouts{std::nullopt, std::chrono::milliseconds(50), std::chrono::milliseconds(60000)};
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request, {}, options),
                              asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error.has_value());
  REQUIRE(ais::tag(result->error->reason) == "Timeout");
  const auto &reason = std::get<ais::Timeout>(result->error->reason);
  REQUIRE(reason.scope == std::optional<ais::TimeoutScope>(ais::TimeoutScope::headers));
  REQUIRE(reason.timeoutMs == std::optional<uint32_t>(50));
}

TEST_CASE("times out waiting for response data between chunks", "[executor][http]") {
  asio::io_context context;
  StreamingTestServer server(context,
                             {"HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\n", "late"},
                             std::chrono::milliseconds(300));
  lazycode::platform::HttpClient client(context.get_executor());
  rex::HttpRequest request;
  request.url = server.url("/stall");
  rex::ExecuteOptions options;
  options.timeouts = ais::Timeouts{std::nullopt, std::chrono::milliseconds(60000), std::chrono::milliseconds(50)};
  auto future = asio::co_spawn(context, runExecute(rex::httpExecute(client), request, {}, options),
                              asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error.has_value());
  REQUIRE(ais::tag(result->error->reason) == "Timeout");
  const auto &reason = std::get<ais::Timeout>(result->error->reason);
  REQUIRE(reason.scope == std::optional<ais::TimeoutScope>(ais::TimeoutScope::chunk));
  REQUIRE(reason.timeoutMs == std::optional<uint32_t>(50));
  REQUIRE(reason.http.has_value());
  REQUIRE(reason.http->status == 200);
}
