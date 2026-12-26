#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

#include "protocol/errors.hpp"
#include "schema/codec.hpp"
#include "server/middleware/schema_error.hpp"

using namespace lazycode;
using namespace lazycode::server::middleware::schema_error;

TEST_CASE("schema-error truncates reasons by JavaScript string length", "[schema-error]") {
  REQUIRE(truncateReason("short") == "short");
  const std::string exact(REASON_LIMIT, 'a');
  REQUIRE(truncateReason(exact) == exact);
  const std::string over(REASON_LIMIT + 5, 'b');
  REQUIRE(truncateReason(over) == std::string(REASON_LIMIT, 'b') + "... (5 more chars)");

  // Six hundred emoji are 1200 UTF-16 code units; slicing at 1024 keeps 512
  // whole emoji and reports the remaining 176 code units.
  std::string emoji;
  for (int index = 0; index < 600; ++index) emoji += "\xF0\x9F\x98\x80";
  const std::string expected = [&emoji] {
    std::string out;
    for (int index = 0; index < 512; ++index) out += "\xF0\x9F\x98\x80";
    return out + "... (176 more chars)";
  }();
  REQUIRE(truncateReason(emoji) == expected);
}

TEST_CASE("schema-error answers response encoding failures with an UnknownError reference", "[schema-error]") {
  const EndpointContext context{"server.generate", "text", "POST", "/api/experimental/generate"};
  int refCalls = 0;
  const auto outcome = transform(Input{"Body", "response text: expected string, got number"}, context, [&refCalls] {
    ++refCalls;
    return "err_deadbeef";
  });
  REQUIRE(refCalls == 1);
  REQUIRE(std::holds_alternative<EncodedFailure>(outcome));
  const auto &failure = std::get<EncodedFailure>(outcome);
  REQUIRE(failure.error.message == "Server failed to encode its response. Check server logs for details.");
  REQUIRE(failure.error.ref == "err_deadbeef");
  REQUIRE(failure.log.level == "ERROR");
  REQUIRE(failure.log.message == schema::Json("failed to encode response"));
  REQUIRE(failure.log.annotations ==
          schema::Json{{"ref", "err_deadbeef"},
                       {"kind", "Body"},
                       {"endpoint", "server.generate.text"},
                       {"route", "POST /api/experimental/generate"},
                       {"reason", "response text: expected string, got number"}});

  const schema::Json body =
      schema::encodeValue<protocol::ApiErrorReason>(protocol::UnknownError{failure.error.message, failure.error.ref});
  REQUIRE(body == schema::Json{{"_tag", "UnknownError"},
                               {"message", "Server failed to encode its response. Check server logs for details."},
                               {"ref", "err_deadbeef"}});

  // Response headers encoding takes the same branch and truncates the reason.
  const std::string longReason(REASON_LIMIT + 3, 'r');
  const auto headers = transform(Input{"ResponseHeaders", longReason}, context,
                                 [] { return "err_11111111"; });
  REQUIRE(std::holds_alternative<EncodedFailure>(headers));
  REQUIRE(std::get<EncodedFailure>(headers).log.annotations["reason"] ==
          schema::Json(std::string(REASON_LIMIT, 'r') + "... (3 more chars)"));
}

TEST_CASE("schema-error reports request decoding failures as InvalidRequestError warnings", "[schema-error]") {
  const EndpointContext context{"server.generate", "text", "POST", "/api/experimental/generate"};
  bool generated = false;
  const auto outcome = transform(Input{"Payload", "prompt: expected string, got number"}, context, [&generated] {
    generated = true;
    return "err_unused";
  });
  REQUIRE_FALSE(generated);
  REQUIRE(std::holds_alternative<RejectedRequest>(outcome));
  const auto &rejected = std::get<RejectedRequest>(outcome);
  REQUIRE(rejected.error == protocol::InvalidRequestError{"prompt: expected string, got number", "Payload", std::nullopt});
  REQUIRE(rejected.log.level == "WARN");
  REQUIRE(rejected.log.message == schema::Json("schema rejection"));
  REQUIRE(rejected.log.annotations ==
          schema::Json{{"kind", "Payload"}, {"reason", "prompt: expected string, got number"}});
  const schema::Json body = schema::encodeValue<protocol::ApiErrorReason>(rejected.error);
  REQUIRE(body == schema::Json{{"_tag", "InvalidRequestError"},
                               {"message", "prompt: expected string, got number"},
                               {"kind", "Payload"}});
}
