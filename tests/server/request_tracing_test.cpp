#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "server/request_tracing.hpp"

using namespace lazycode::server::request_tracing;

TEST_CASE("request-tracing redacts URL credentials after Effect's default query names", "[server][request-tracing]") {
  const std::vector<std::string> expected = {
      "X-Amz-Signature",
      "X-Amz-Credential",
      "X-Amz-Security-Token",
      "AWSAccessKeyId",
      "Signature",
      "sig",
      "X-Goog-Signature",
      "auth_token",
      "ticket",
  };
  const auto &names = redactedUrlParams();
  REQUIRE(names.size() == expected.size());
  for (std::size_t index = 0; index < expected.size(); ++index) {
    CHECK(std::string(names[index]) == expected[index]);
  }
  CHECK(AUTH_TOKEN_QUERY == "auth_token");
  CHECK(lazycode::protocol::groups::MACHINE_FILE_TICKET_QUERY == "ticket");
}

TEST_CASE("request-tracing exposes the tracing helper that strips ambient parents", "[server][request-tracing]") {
  using lazycode::util::tracing::SpanContext;
  lazycode::util::tracing::setCurrentSpan(SpanContext{.traceId = "t", .spanId = "s", .parentSpanId = "p"});
  const auto inside = withoutParentSpan([] { return lazycode::util::tracing::currentSpan(); });
  REQUIRE(inside.has_value());
  CHECK(inside->parentSpanId.empty());
  CHECK(lazycode::util::tracing::currentSpan()->parentSpanId == "p");
  lazycode::util::tracing::setCurrentSpan(std::nullopt);
}
