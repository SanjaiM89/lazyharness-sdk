#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>

#include "client/client_error.hpp"

using namespace lazycode::client::client_error;
using lazycode::schema::Json;

TEST_CASE("client error reasons keep their generated wire names", "[client-error]") {
  CHECK(toString(Reason::transport) == "Transport");
  CHECK(toString(Reason::unexpectedStatus) == "UnexpectedStatus");
  CHECK(toString(Reason::unsupportedContentType) == "UnsupportedContentType");
  CHECK(toString(Reason::malformedResponse) == "MalformedResponse");
  CHECK(toString(Reason::sseEventTooLarge) == "SseEventTooLarge");

  CHECK(reasonFromString("Transport") == std::optional<Reason>(Reason::transport));
  CHECK(reasonFromString("UnexpectedStatus") == std::optional<Reason>(Reason::unexpectedStatus));
  CHECK(reasonFromString("UnsupportedContentType") == std::optional<Reason>(Reason::unsupportedContentType));
  CHECK(reasonFromString("MalformedResponse") == std::optional<Reason>(Reason::malformedResponse));
  CHECK(reasonFromString("SseEventTooLarge") == std::optional<Reason>(Reason::sseEventTooLarge));
  CHECK_FALSE(reasonFromString("transport").has_value());
  CHECK_FALSE(reasonFromString("").has_value());
}

TEST_CASE("promise client errors describe the failure in the message", "[client-error]") {
  const PromiseError transport = PromiseError(Reason::transport, Options{std::nullopt, Cause{"boom", "Unable to connect"}});
  CHECK(PromiseError::name == "ClientError");
  CHECK(transport.reason == Reason::transport);
  CHECK(transport.message == "Transport: Unable to connect");
  REQUIRE(transport.cause.has_value());
  CHECK(transport.cause->value == "boom");
  CHECK(transport.cause->message == std::optional<std::string>("Unable to connect"));

  const PromiseError status =
      PromiseError(Reason::unexpectedStatus, Options{std::string("500"), Cause{Json{{"status", 500}}, std::nullopt}});
  CHECK(status.message == "UnexpectedStatus: 500");
  REQUIRE(status.cause.has_value());
  CHECK(status.cause->value == Json{{"status", 500}});

  const PromiseError contentType = PromiseError(Reason::unsupportedContentType, Options{std::string("text/html"), std::nullopt});
  CHECK(contentType.message == "UnsupportedContentType: text/html");

  const PromiseError missingDetail = PromiseError(Reason::sseEventTooLarge);
  CHECK(missingDetail.message == "SseEventTooLarge");
  CHECK_FALSE(missingDetail.cause.has_value());

  const PromiseError emptyDetail = PromiseError(Reason::malformedResponse, Options{std::string(""), std::nullopt});
  CHECK(emptyDetail.message == "MalformedResponse");

  const PromiseError nonErrorCause = PromiseError(Reason::transport, Options{std::nullopt, Cause{Json{{"code", 7}}, std::nullopt}});
  CHECK(nonErrorCause.message == "Transport");

  const PromiseError explicitWins =
      PromiseError(Reason::transport, Options{std::string("socket closed"), Cause{"boom", "Unable to connect"}});
  CHECK(explicitWins.message == "Transport: socket closed");
}

TEST_CASE("effect client error is a tagged schema with an opaque defect cause", "[client-error]") {
  using lazycode::schema::decode;
  using lazycode::schema::encode;

  TaggedError error;
  error.cause = Json{{"name", "Error"}, {"message", "Unable to connect"}};
  const Json encoded = encode(error);
  CHECK(encoded == Json{{"_tag", "ClientError"}, {"cause", {{"name", "Error"}, {"message", "Unable to connect"}}}});

  const auto decoded = decode<TaggedError>(encoded);
  REQUIRE(decoded.hasValue());
  CHECK(decoded.value() == error);

  const auto scalarCause = decode<TaggedError>(Json{{"_tag", "ClientError"}, {"cause", 42}});
  REQUIRE(scalarCause.hasValue());
  CHECK(scalarCause.value().cause == 42);

  const auto wrongTag = decode<TaggedError>(Json{{"_tag", "OtherError"}, {"cause", nullptr}});
  REQUIRE_FALSE(wrongTag.hasValue());
  REQUIRE_FALSE(wrongTag.error().issues.empty());
  CHECK(wrongTag.error().issues[0].path == "_tag");

  const auto missingCause = decode<TaggedError>(Json{{"_tag", "ClientError"}});
  REQUIRE_FALSE(missingCause.hasValue());
  REQUIRE_FALSE(missingCause.error().issues.empty());
  CHECK(missingCause.error().issues[0].path == "cause");

  const auto notObject = decode<TaggedError>(Json::array());
  CHECK_FALSE(notObject.hasValue());
}
