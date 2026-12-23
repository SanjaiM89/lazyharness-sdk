#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

#include "protocol/errors.hpp"

using namespace lazycode::protocol;
using lazycode::schema::decode;
using lazycode::schema::encode;

TEST_CASE("API errors carry their tag, status and fields", "[protocol-errors]") {
  const ApiErrorReason notFound = SessionNotFoundError{"s_1", "no such session"};
  REQUIRE(tag(notFound) == "SessionNotFoundError");
  REQUIRE(httpStatus(notFound) == 404);

  const ApiErrorReason busy = SessionBusyError{"s_1", "busy"};
  REQUIRE(tag(busy) == "SessionBusyError");
  REQUIRE(httpStatus(busy) == 409);

  const ApiErrorReason unavailable = ServiceUnavailableError{"down", "db"};
  REQUIRE(httpStatus(unavailable) == 503);
}

TEST_CASE("API errors round-trip through their codec", "[protocol-errors]") {
  const ApiErrorReason value =
      ProviderRequestError{"openai", "rate_limit", "slow down", std::optional<int>{429}, std::optional<int>{2000}};
  const lazycode::schema::Json encoded = encode<ApiErrorReason>(value);
  REQUIRE(encoded.at("_tag") == "ProviderRequestError");
  REQUIRE(encoded.at("providerID") == "openai");
  REQUIRE(encoded.at("reason") == "rate_limit");
  REQUIRE(encoded.at("status") == 429);
  REQUIRE(encoded.at("retryAfterMs") == 2000);
  REQUIRE(decode<ApiErrorReason>(encoded).value() == value);

  const ApiErrorReason minimal = MessageNotFoundError{"s_1", "m_1", "gone"};
  const lazycode::schema::Json minimalJson = encode<ApiErrorReason>(minimal);
  REQUIRE(!minimalJson.contains("status"));
  REQUIRE(decode<ApiErrorReason>(minimalJson).value() == minimal);
}

TEST_CASE("API error decoding rejects unknown tags and literals", "[protocol-errors]") {
  REQUIRE(!decode<ApiErrorReason>(lazycode::schema::Json{{"_tag", "BogusError"}}));
  REQUIRE(!decode<ApiErrorReason>(lazycode::schema::Json{
              {"_tag", "RpcInternalError"}, {"type", "rpc.other"}, {"message", "x"}}));
}
