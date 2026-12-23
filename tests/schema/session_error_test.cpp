#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "schema/llm.hpp"
#include "schema/session_error.hpp"

using namespace lazycode::schema;

TEST_CASE("exports one identified open envelope", "[session-error]") {
  REQUIRE(session_error::identifier == "Session.StructuredError");
}

TEST_CASE("round trips current and future error types through JSON", "[session-error]") {
  const std::vector<session_error::Error> values = {
      {.type = "provider.rate-limit", .message = "Slow down"},
      {.type = "provider.rate-limit",
       .message = "Slow down",
       .status = 429,
       .response = session_error::Error::Response{.body = R"({"error":{}})"}},
      {.type = "provider.auth", .message = "Authentication failed"},
      {.type = "provider.free-limit", .message = "Free usage limit reached", .status = 429, .retryAfterMs = 3'600'000},
      {.type = "provider.future-condition", .message = "A future provider failure"},
      {.type = "unknown", .message = "Unexpected"},
  };
  for (const auto &value : values) {
    const Json encoded = encode(value);
    const auto decoded = decode<session_error::Error>(encoded);
    REQUIRE(decoded.hasValue());
    REQUIRE(decoded.value() == value);
  }
}

TEST_CASE("accepts future fields while exposing only the stable envelope", "[session-error]") {
  const auto decoded =
      decode<session_error::Error>({{"type", "provider.timeout"}, {"message", "Timeout"}, {"retryable", true}});
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == Json{{"type", "provider.timeout"}, {"message", "Timeout"}});
}

TEST_CASE("rejects missing envelope fields", "[session-error]") {
  REQUIRE_FALSE(decode<session_error::Error>({{"type", "provider.auth"}}).hasValue());
  REQUIRE_FALSE(decode<session_error::Error>({{"message", "Missing type"}}).hasValue());
  REQUIRE_FALSE(
      decode<session_error::Error>({{"type", "provider.auth"}, {"message", "Failed"}, {"response", Json::object()}})
          .hasValue());
}

TEST_CASE("FinishReason is the closed normalized provider set", "[session-error]") {
  for (const char *reason : {"stop", "length", "tool-calls", "content-filter", "error", "unknown"}) {
    const auto decoded = decode<llm::FinishReason>(reason);
    REQUIRE(decoded.hasValue());
    REQUIRE(encode(decoded.value()) == reason);
  }
  REQUIRE_FALSE(decode<llm::FinishReason>("other").hasValue());
}
