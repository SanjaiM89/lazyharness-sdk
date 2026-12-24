#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::schema;
using lazycode::schema::decode;
using lazycode::schema::encode;
using lazycode::schema::Json;

TEST_CASE("transport errors serialize execution facts", "[ai-errors]") {
  Network reason;
  reason.message = "Connection closed";
  reason.transport = TransportType::websocket;
  reason.operation = TransportOperation::read;
  reason.phase = NetworkPhase::receive;
  reason.delivery = Delivery::ambiguous;
  reason.recovery = Recovery::fail;

  const AIErrorReason value = reason;
  const Json encoded = encode<AIErrorReason>(value);
  REQUIRE(encoded == Json{{"_tag", "Network"},
                          {"message", "Connection closed"},
                          {"transport", "websocket"},
                          {"operation", "read"},
                          {"phase", "receive"},
                          {"delivery", "ambiguous"},
                          {"recovery", "fail"}});
  REQUIRE(decode<AIErrorReason>(encoded).value() == value);
}

TEST_CASE("AI errors serialize diagnostics only on their typed reason", "[ai-errors]") {
  ContextOverflow overflow;
  overflow.message = "Invalid provider response";
  overflow.body = "{\"error\":";
  overflow.http = HttpContext{"https://provider.test/v1/messages", 400, {{"request-id", "req_123"}}};
  overflow.cause = Defect{"SyntaxError", "Unexpected end of JSON input", "stack trace"};
  overflow.code = "context_length_exceeded";

  const AIError error{overflow, std::nullopt};
  const Json encoded = encode<AIError>(error);
  REQUIRE(encoded == Json{{"_tag", "AI.Error"},
                          {"reason", Json{{"_tag", "ContextOverflow"},
                                          {"message", "Invalid provider response"},
                                          {"body", "{\"error\":"},
                                          {"http", Json{{"url", "https://provider.test/v1/messages"},
                                                        {"status", 400},
                                                        {"headers", {{"request-id", "req_123"}}}}},
                                          {"cause", Json{{"name", "SyntaxError"},
                                                         {"message", "Unexpected end of JSON input"},
                                                         {"stack", "stack trace"}}},
                                          {"code", "context_length_exceeded"}}}});

  const AIError decoded = decode<AIError>(encoded).value();
  REQUIRE(decoded.message() == "Invalid provider response");
  REQUIRE(std::holds_alternative<ContextOverflow>(decoded.reason));
  const auto &reason = std::get<ContextOverflow>(decoded.reason);
  REQUIRE(reason.body == "{\"error\":");
  REQUIRE(reason.http == std::get<ContextOverflow>(error.reason).http);
  REQUIRE(reason.code == "context_length_exceeded");
  REQUIRE(reason.cause->name == "SyntaxError");
}

TEST_CASE("AI error reasons are tagged Errors with required messages", "[ai-errors]") {
  std::vector<AIErrorReason> reasons;
  reasons.push_back(InvalidRequest{ProviderReportFields{ReasonFields{"Invalid request"}, std::nullopt}, "model"});
  reasons.push_back(Unsupported{ReasonFields{"Unsupported operation"}, "compact", ProviderID("fake-provider"),
                                RouteID("fake-route")});
  reasons.push_back(Authentication{ProviderReportFields{ReasonFields{"Missing credentials"}, std::nullopt}});
  reasons.push_back(RateLimit{ProviderReportFields{ReasonFields{"Rate limited"}, std::nullopt}, std::nullopt,
                              std::nullopt});
  reasons.push_back(QuotaExceeded{ProviderReportFields{ReasonFields{"Quota exceeded"}, std::nullopt}, std::nullopt});
  reasons.push_back(ContentFilter{ProviderReportFields{ReasonFields{"Content blocked"}, std::nullopt}});
  reasons.push_back(Provider{ProviderReportFields{ReasonFields{"Provider failed"}, std::nullopt},
                             ProviderProblem::internal, std::nullopt});
  reasons.push_back(Network{ReasonFields{"Connection failed"}, std::nullopt, TransportType::http,
                            TransportOperation::request});
  reasons.push_back(InvalidOutput{ProviderReportFields{ReasonFields{"Invalid output"}, std::nullopt}, std::nullopt});
  reasons.push_back(Provider{ProviderReportFields{ReasonFields{"Unknown failure"}, std::nullopt},
                             ProviderProblem::unknown, std::nullopt});
  reasons.push_back(Timeout{ReasonFields{"Timed out"}, TimeoutScope::poll, 5000, std::nullopt, std::nullopt});

  const std::vector<std::string> expectedTags = {"InvalidRequest", "Unsupported", "Authentication", "RateLimit",
                                                "QuotaExceeded", "ContentFilter", "Provider",      "Network",
                                                "InvalidOutput",  "Provider",    "Timeout"};
  std::vector<std::string> actualTags;
  for (const auto &reason : reasons) actualTags.push_back(std::string(tag(reason)));
  REQUIRE(actualTags == expectedTags);

  for (const auto &reason : reasons) {
    const Json encoded = encode<AIErrorReason>(reason);
    const AIErrorReason decoded = decode<AIErrorReason>(encoded).value();
    REQUIRE(tag(decoded) == tag(reason));
    REQUIRE(message(decoded) == message(reason));
    Json missing = encoded;
    missing.erase("message");
    REQUIRE_FALSE(decode<AIErrorReason>(missing).hasValue());
  }

  REQUIRE_FALSE(decode<AIErrorReason>(Json{{"_tag", "Timeout"}, {"message", "Timed out"}, {"timeoutMs", -1}}).hasValue());
  REQUIRE_FALSE(decode<AIErrorReason>(Json{{"_tag", "Timeout"}, {"message", "Timed out"}, {"timeoutMs", 1.5}}).hasValue());
}

TEST_CASE("HTTP error context requires an observed response", "[ai-errors]") {
  const auto decodeHttp = [](const Json &value) { return decode<HttpContext>(value); };
  REQUIRE_FALSE(decodeHttp(Json{{"status", 400}, {"headers", Json::object()}}).hasValue());
  REQUIRE_FALSE(decodeHttp(Json{{"url", "https://provider.test"}, {"headers", Json::object()}}).hasValue());
  REQUIRE_FALSE(decodeHttp(Json{{"url", "https://provider.test"}, {"status", 400}}).hasValue());
  REQUIRE_FALSE(decodeHttp(Json{{"url", "https://provider.test"}, {"status", 0}, {"headers", Json::object()}}).hasValue());
  REQUIRE(decodeHttp(Json{{"url", "https://provider.test"}, {"status", 400}, {"headers", Json::object()}}).hasValue());
}

TEST_CASE("AI error retryability follows the reason and the provider hint", "[ai-errors]") {
  RateLimit rateLimit;
  rateLimit.message = "slow down";
  REQUIRE(isRetryable(rateLimit));

  Provider provider;
  provider.message = "failed";
  REQUIRE(isRetryable(provider));

  Timeout timeout;
  timeout.message = "timed out";
  REQUIRE(isRetryable(timeout));
  timeout.scope = TimeoutScope::poll;
  REQUIRE_FALSE(isRetryable(timeout));

  Network network;
  network.message = "closed";
  network.operation = TransportOperation::write;
  network.delivery = Delivery::accepted;
  REQUIRE_FALSE(isRetryable(network));
  network.operation = TransportOperation::read;
  REQUIRE(isRetryable(network));
  network.delivery = Delivery::rejected;
  REQUIRE_FALSE(isRetryable(network));

  InvalidRequest invalid;
  invalid.message = "bad";
  REQUIRE_FALSE(isRetryable(invalid));
  invalid.http = HttpContext{"https://provider.test", 429, {{"x-should-retry", "true"}}};
  REQUIRE(isRetryable(invalid));
  invalid.http->headers["x-should-retry"] = "false";
  REQUIRE_FALSE(isRetryable(invalid));
}

TEST_CASE("withContext enriches a reported failure", "[ai-errors]") {
  InvalidRequest reason;
  reason.message = "bad request";
  const AIErrorReason enriched =
      withContext(reason, std::string(R"({"error":{"code":"model_not_found"}})"), std::nullopt);
  REQUIRE(code(enriched) == std::optional<std::string>("model_not_found"));

  const AIErrorReason untouched = withContext(reason, std::nullopt, std::nullopt);
  REQUIRE_FALSE(code(untouched).has_value());
}
