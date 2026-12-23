#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/provider_error.hpp"
#include "provider_error_helpers.hpp"

using namespace provider_error_test;

TEST_CASE("classifies provider envelopes without separate code inputs", "[provider-error]") {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {R"({"type":"error","error":{"type":"overloaded_error","message":"Try again"}})", "Provider"},
      {R"({"error":{"code":"insufficient_quota","message":"Request failed"}})", "QuotaExceeded"},
      {R"({"type":"response.failed","response":{"error":{"code":"authentication_error","message":"Denied"}}})",
       "Authentication"},
      {R"({"error":{"code":429,"status":"RESOURCE_EXHAUSTED","message":"Try again"}})", "Provider"},
      {R"({"exception":{"type":"throttlingException","details":{"message":"Try again"}}})", "RateLimit"},
  };
  for (const auto &[rawBody, expected] : cases) {
    INFO(rawBody);
    const auto reason = pe::classifyProviderFailure({.message = "Request failed", .rawBody = rawBody});
    REQUIRE(tagOf(reason) == expected);
    REQUIRE(bodyOf(reason) == rawBody);
  }
}

TEST_CASE("classifies separately supplied SDK data without replacing the response body", "[provider-error]") {
  const Json data = {{"error", {{"code", "authentication_error"}}}};
  const std::vector<Json> values = {data, Json(data.dump())};
  for (const auto &value : values) {
    const auto reason = pe::classifyProviderFailure(
        {.message = "Request failed", .status = 400, .rawBody = R"({"message":"Request failed"})", .data = std::optional<Json>(value)});
    REQUIRE(tagOf(reason) == "Authentication");
    REQUIRE(bodyOf(reason) == R"({"message":"Request failed"})");
  }
}

TEST_CASE("classifies Workers AI context window rejections as context overflow despite HTTP 413",
          "[provider-error]") {
  const std::string message =
      "AiError: Ai: The estimated number of input and maximum output tokens (900047) exceeded this model context window limit (32000). (17851589-f2e6-405d-b67c-5550e52ee1c1)";
  const auto reason = pe::classifyProviderFailure(
      {.message = message,
       .status = 413,
       .rawBody = Json{{"errors", {{{"message", message}, {"code", 5021}}}},
                       {"success", false},
                       {"result", Json::object()},
                       {"messages", Json::array()}}
                      .dump()});
  REQUIRE(tagOf(reason) == "ContextOverflow");
}

TEST_CASE("classifies Amazon Nova input token rejections as context overflow", "[provider-error]") {
  const std::string message =
      "The model returned the following errors: Input Tokens Exceeded: Number of input tokens exceeds maximum length. Please update the input to try again.";
  const Json body = {
      {"headers",
       {{":exception-type", {{"type", "string"}, {"value", "validationException"}}},
        {":content-type", {{"type", "string"}, {"value", "application/json"}}},
        {":message-type", {{"type", "string"}, {"value", "exception"}}}}},
      {"body", Json{{"message", message}}.dump()},
  };
  const auto reason = pe::classifyProviderFailure({.message = message, .rawBody = body.dump()});
  REQUIRE(tagOf(reason) == "ContextOverflow");
}

TEST_CASE("separates Cohere prompt overflow from output limit rejections", "[provider-error]") {
  const auto classify = [](const std::string &message) {
    return classifyTag(
        {.message = message, .status = 400, .rawBody = Json{{"error_type", "TOO_MANY_TOKENS"}, {"message", message}}.dump()});
  };
  REQUIRE(classify("too many tokens: size limit exceeded by 168512 tokens. Try using shorter or fewer inputs. The "
                   "limit for this model is 132000 tokens.") == "ContextOverflow");
  REQUIRE(classify("too many tokens: max tokens must be less than or equal to 4096, the maximum output length for "
                   "this model - received 1000000.") == "InvalidRequest");
}

TEST_CASE("classifies invalid API keys reported as HTTP 400 as authentication failures", "[provider-error]") {
  Json google = Json::object();
  google["error"] = {
      {"code", 400},
      {"message", "API key not valid. Please pass a valid API key."},
      {"status", "INVALID_ARGUMENT"},
      {"details",
       Json::array({
           Json{{"@type", "type.googleapis.com/google.rpc.ErrorInfo"},
                {"reason", "API_KEY_INVALID"},
                {"domain", "googleapis.com"}},
           Json{{"@type", "type.googleapis.com/google.rpc.LocalizedMessage"},
                {"locale", "en-US"},
                {"message", "API key not valid. Please pass a valid API key."}},
       })},
  };
  REQUIRE(classifyTag({.message = "API key not valid. Please pass a valid API key.",
                       .status = 400,
                       .rawBody = google.dump()}) == "Authentication");
  REQUIRE(classifyTag(
              {.message = "Incorrect API key provided. You can obtain an API key from https://console.x.ai.",
               .status = 400,
               .rawBody = R"({"code":"invalid-argument","error":"Incorrect API key provided."})"}) ==
          "Authentication");
}

TEST_CASE("classifies overflow signals buried in the raw payload when the summary is vague",
          "[provider-error]") {
  const auto reason = pe::classifyProviderFailure(
      {.message = "Request failed",
       .rawBody = R"({"error":{"message":"This model's maximum context length is 40960 tokens"}})"});
  REQUIRE(tagOf(reason) == "ContextOverflow");
}

TEST_CASE("extracts nested codes from the raw payload", "[provider-error]") {
  REQUIRE(classifyTag({.message = "Request failed",
                       .rawBody = R"({"error":{"code":"insufficient_quota"}})"}) == "QuotaExceeded");
  REQUIRE(classifyTag({.message = "Unknown Model, please check the model code.",
                       .rawBody = R"({"type":"response.failed","response":{"error":{"code":"model_not_found"}}})"}) ==
          "InvalidRequest");
  REQUIRE(classifyTag(
              {.message = "Your GLM Coding Plan package has expired and is temporarily unavailable.",
               .rawBody = R"({"type":"response.failed","response":{"error":{"code":"permission_denied"}}})"}) ==
          "Authentication");
}

TEST_CASE("reads messages from common error body layouts", "[provider-error]") {
  const std::vector<std::string> bodies = {
      R"({"error":{"message":"Invalid API Key","type":"invalid_request_error"}})",
      R"({"code":"invalid-argument","error":"Incorrect API key provided."})",
      R"({"message":"1 validation error detected"})",
      R"({"Message":"Invalid API Key format: Must start with pre-defined prefix"})",
      R"({"type":"about:blank","title":"Gone","status":410,"detail":"The model has reached its end of life"})",
      R"({"result":null,"success":false,"errors":[{"code":10000,"message":"Authentication error"}]})",
  };
  std::vector<std::optional<std::string>> messages;
  for (const auto &body : bodies) messages.push_back(pe::providerErrorMessage(body));
  REQUIRE(messages == std::vector<std::optional<std::string>>{
                          "Invalid API Key",
                          "Incorrect API key provided.",
                          "1 validation error detected",
                          "Invalid API Key format: Must start with pre-defined prefix",
                          "The model has reached its end of life",
                          "Authentication error",
                      });
}

TEST_CASE("prefers the nested error message over a top-level message", "[provider-error]") {
  REQUIRE(pe::providerErrorMessage(R"({"message":"Bad Request","error":{"message":"model not found"}})") ==
          "model not found");
}

TEST_CASE("unwraps array-wrapped Google/Vertex error envelopes for message and code", "[provider-error]") {
  const std::string quotaMessage =
      "Quota exceeded for aiplatform.googleapis.com/global_online_prediction_requests_per_base_model";
  const std::string quotaBody =
      Json::array({{{"error",
                     {{"code", 429}, {"message", quotaMessage}, {"status", "RESOURCE_EXHAUSTED"}}}}}).dump();

  const auto extracted = pe::providerErrorMessage(quotaBody);
  REQUIRE(extracted == quotaMessage);

  const auto quotaError = errorOf(pe::classifyProviderFailure(
      {.message = extracted.value_or(""), .status = 429, .rawBody = quotaBody}));
  REQUIRE(tagOf(quotaError.reason) == "QuotaExceeded");
  REQUIRE(quotaError.message() == quotaMessage);
  REQUIRE(quotaError.code() == "RESOURCE_EXHAUSTED");

  const std::string authBody =
      Json::array({{{"error",
                     {{"code", 400},
                      {"message", "API key not valid."},
                      {"status", "INVALID_ARGUMENT"},
                      {"details",
                       {{{"@type", "type.googleapis.com/google.rpc.ErrorInfo"}, {"reason", "API_KEY_INVALID"}}}}}}}})
          .dump();
  const auto authError = errorOf(pe::classifyProviderFailure(
      {.message = pe::providerErrorMessage(authBody).value_or(""), .status = 400, .rawBody = authBody}));
  REQUIRE(tagOf(authError.reason) == "Authentication");
  REQUIRE(authError.message() == "API key not valid.");
  REQUIRE(authError.code() == "INVALID_ARGUMENT");
}

TEST_CASE("ignores blank, non-string, non-JSON, and non-singleton-error array messages", "[provider-error]") {
  const std::vector<std::string> nonSingletonArrays = {
      "[]",
      R"([{"message":"outer"}])",
      R"([{"error":"plain"}])",
      R"([{"error":{"message":"a"}},{"error":{"message":"b"}}])",
  };
  std::vector<std::optional<std::string>> messages = {
      pe::providerErrorMessage(R"({"error":{"message":"  "}})"),
      pe::providerErrorMessage(R"({"message":{"detail":[{"msg":"too high"}]}})"),
      pe::providerErrorMessage(R"({"errors":[]})"),
      pe::providerErrorMessage("invalid parameter"),
  };
  for (const auto &rawBody : nonSingletonArrays) messages.push_back(pe::providerErrorMessage(rawBody));
  REQUIRE(messages == std::vector<std::optional<std::string>>(8));
  for (const auto &rawBody : nonSingletonArrays) {
    REQUIRE(!errorOf(pe::classifyProviderFailure({.message = "failed", .rawBody = rawBody})).code().has_value());
  }
}

TEST_CASE("each reason says whether sending again may work, and the guards read any value",
          "[provider-error]") {
  const auto reason = [](auto value) -> ais::AIErrorReason { return value; };

  ais::Unsupported unsupported;
  unsupported.message = "failed";
  unsupported.operation = "compact";
  ais::ProviderConfiguration configuration;
  configuration.message = "failed";
  configuration.provider = "azure";
  ais::InvalidOutput invalidOutput;
  invalidOutput.message = "failed";
  invalidOutput.route = "openai-chat";

  const auto timeout = [](std::optional<ais::TimeoutScope> scope,
                          std::optional<uint32_t> timeoutMs = std::nullopt) {
    ais::Timeout value;
    value.message = "failed";
    value.operation = ais::TransportOperation::read;
    value.scope = scope;
    value.timeoutMs = timeoutMs;
    return value;
  };
  const auto network = [](std::optional<ais::Delivery> delivery, ais::TransportOperation operation) {
    ais::Network value;
    value.message = "socket hang up";
    value.transport = ais::TransportType::websocket;
    value.operation = operation;
    value.delivery = delivery;
    return value;
  };

  const std::vector<std::pair<ais::AIErrorReason, bool>> cases = {
      {reason(reasonWith<ais::ContextOverflow>("failed")), false},
      {reason(reasonWith<ais::PayloadTooLarge>("failed")), false},
      {reason(reasonWith<ais::MediaLimit>("failed")), false},
      {reason(reasonWith<ais::InvalidReasoning>("failed")), false},
      {reason(reasonWith<ais::InvalidRequest>("failed")), false},
      {reason(unsupported), false},
      {reason(configuration), false},
      {reason(reasonWith<ais::Authentication>("failed")), false},
      {reason(reasonWith<ais::RateLimit>("failed")), true},
      {reason(reasonWith<ais::QuotaExceeded>("failed")), false},
      {reason(reasonWith<ais::ContentFilter>("failed")), false},
      {reason(providerReason("failed", ais::ProviderProblem::internal)), true},
      {reason(providerReason("failed", ais::ProviderProblem::incomplete_stream)), true},
      {reason(providerReason("failed", ais::ProviderProblem::unknown)), true},
      {reason(invalidOutput), false},
      {reason(timeout(ais::TimeoutScope::headers)), true},
      {reason(timeout(ais::TimeoutScope::chunk)), true},
      {reason(timeout(ais::TimeoutScope::total)), true},
      {reason(timeout(std::nullopt)), true},
      {reason(timeout(ais::TimeoutScope::poll, 1000)), false},
      {reason(network(std::nullopt, ais::TransportOperation::read)), true},
      {reason(network(ais::Delivery::accepted, ais::TransportOperation::write)), false},
      {reason(network(ais::Delivery::rejected, ais::TransportOperation::read)), false},
  };

  for (const auto &[value, retryable] : cases) {
    INFO(tagOf(value));
    REQUIRE(errorOf(value).isRetryable() == retryable);
    REQUIRE(ais::isRetryable(value) == retryable);
  }
  REQUIRE(ais::isContextOverflow(cases[0].first));
  REQUIRE(!ais::isContextOverflow(cases[4].first));
}

TEST_CASE("status", "[provider-error]") {
  ais::RateLimit rateLimitReason;
  rateLimitReason.message = "Rate limit reached";
  rateLimitReason.http = http("https://api.test/v1", 429, {{"retry-after", "2"}});
  rateLimitReason.retryAfterMs = 2000;
  const auto rateLimit = errorOf(rateLimitReason);
  const std::string invalidBody =
      R"({"error":{"message":"model not found","type":"invalid_request_error","code":"model_not_found"}})";
  const auto invalidRequest = errorOf(pe::classifyProviderFailure(
      {.message = pe::providerErrorMessage(invalidBody).value_or(""),
       .status = 404,
       .rawBody = invalidBody,
       .http = http("https://api.test/v1", 404)}));
  ais::Network transportReason;
  transportReason.message = "socket hang up";
  transportReason.transport = ais::TransportType::http;
  transportReason.operation = ais::TransportOperation::request;
  const auto transport = errorOf(transportReason);

  REQUIRE(rateLimit.status() == 429);
  REQUIRE(invalidRequest.status() == 404);
  REQUIRE(!transport.status().has_value());
}

TEST_CASE("code", "[provider-error]") {
  const auto rateLimit = errorOf(reasonWith<ais::RateLimit>("Rate limit reached"));
  const std::string invalidBody =
      R"({"error":{"message":"model not found","type":"invalid_request_error","code":"model_not_found"}})";
  const auto invalidRequest = errorOf(pe::classifyProviderFailure(
      {.message = pe::providerErrorMessage(invalidBody).value_or(""), .status = 404, .rawBody = invalidBody}));
  ais::Network transportReason;
  transportReason.message = "socket hang up";
  transportReason.transport = ais::TransportType::http;
  transportReason.operation = ais::TransportOperation::read;
  const auto transport = errorOf(transportReason);

  REQUIRE(!rateLimit.code().has_value());
  REQUIRE(invalidRequest.code() == "model_not_found");
  REQUIRE(!transport.code().has_value());

  ais::Network reset;
  reset.message = "reset";
  reset.transport = ais::TransportType::http;
  reset.operation = ais::TransportOperation::read;
  reset.code = "ECONNRESET";
  REQUIRE(errorOf(reset).code() == "ECONNRESET");
}

TEST_CASE("isRetryable", "[provider-error]") {
  const auto rateLimit = errorOf(reasonWith<ais::RateLimit>("Rate limit reached"));
  const auto invalidRequest = errorOf(reasonWith<ais::InvalidRequest>("bad"));
  ais::Network transportReason;
  transportReason.message = "socket hang up";
  transportReason.transport = ais::TransportType::http;
  transportReason.operation = ais::TransportOperation::request;
  const auto transport = errorOf(transportReason);

  REQUIRE(tagOf(invalidRequest.reason) == "InvalidRequest");
  REQUIRE(rateLimit.isRetryable());
  REQUIRE(!invalidRequest.isRetryable());
  REQUIRE(transport.isRetryable());
}

TEST_CASE("a Go-active free-limit refusal stays a non-retryable quota even with a retry hint",
          "[provider-error]") {
  const std::string body =
      Json{{"type", "error"},
           {"error", {{"type", "FreeLimitGoActiveError"}, {"message", "Free usage limit reached."}}},
           {"metadata", {{"workspace", "wrk_go"}, {"reason", "go_active"}}}}
          .dump();
  const auto failure = pe::classifyProviderFailure(
      {.message = "Free usage limit reached.", .status = 429, .rawBody = body});
  REQUIRE(tagOf(failure) == "QuotaExceeded");

  ais::QuotaExceeded reason;
  reason.message = "Free usage limit reached.";
  reason.body = body;
  reason.http = http("https://opencode.ai/inference/openai/v1/chat/completions", 429,
                     {{"x-should-retry", "true"}});
  REQUIRE(!errorOf(reason).isRetryable());
}

TEST_CASE("x-should-retry applies to failed responses, not streams that drop after a successful one",
          "[provider-error]") {
  const auto failure = [](int status, const std::string &hint) {
    ais::Network reason;
    reason.message = "Connection lost while reading the response: ECONNRESET";
    reason.transport = ais::TransportType::http;
    reason.operation = ais::TransportOperation::read;
    reason.code = "ECONNRESET";
    reason.http = http("https://api.test/v1", status, {{"x-should-retry", hint}});
    return errorOf(reason);
  };

  REQUIRE(!failure(500, "false").isRetryable());
  REQUIRE(failure(500, "true").isRetryable());
  REQUIRE(failure(200, "false").isRetryable());
}

TEST_CASE("retryAfterMs", "[provider-error]") {
  const auto rateLimit = [] { ais::RateLimit value = reasonWith<ais::RateLimit>("Rate limit reached"); value.retryAfterMs = 2000; return errorOf(value); }();
  const auto invalidRequest = errorOf(reasonWith<ais::InvalidRequest>("bad"));
  ais::Network transportReason;
  transportReason.message = "socket hang up";
  transportReason.transport = ais::TransportType::http;
  transportReason.operation = ais::TransportOperation::request;
  const auto transport = errorOf(transportReason);

  REQUIRE(rateLimit.retryAfterMs() == 2000);
  REQUIRE(!invalidRequest.retryAfterMs().has_value());
  REQUIRE(!transport.retryAfterMs().has_value());
}

TEST_CASE("withContext extracts provider codes when code was omitted and ignores non-provider reasons",
          "[provider-error]") {
  const std::string body = R"({"error":{"code":"model_not_found","message":"bad"}})";
  const auto fromBody = ais::withContext(reasonWith<ais::InvalidRequest>("bad"), body, std::nullopt);
  REQUIRE(tagOf(fromBody) == "InvalidRequest");
  REQUIRE(codeOf(fromBody) == "model_not_found");

  const auto bedrock = http(
      "https://bedrock-runtime.us-east-1.amazonaws.com/model/claude/converse-stream", 429,
      {{"x-amzn-errortype", "ThrottlingException:http://internal.amazon.com/coral/com.amazon.bedrock/"}});
  const auto fromHeader = ais::withContext(reasonWith<ais::RateLimit>("throttled"), std::nullopt, bedrock);
  REQUIRE(tagOf(fromHeader) == "RateLimit");
  REQUIRE(codeOf(fromHeader) == "ThrottlingException");

  ais::InvalidRequest already;
  already.message = "bad";
  already.code = "already_set";
  const auto preserved = ais::withContext(already, body, std::nullopt);
  REQUIRE(codeOf(preserved) == "already_set");

  ais::Network networkReason;
  networkReason.message = "reset";
  networkReason.transport = ais::TransportType::http;
  networkReason.operation = ais::TransportOperation::read;
  const auto network = ais::withContext(networkReason, body, bedrock);
  REQUIRE(!codeOf(network).has_value());

  const auto timeoutReason = ais::withContext(reasonWith<ais::Timeout>("timed out"), body, bedrock);
  REQUIRE(tagOf(timeoutReason) == "Timeout");
}
