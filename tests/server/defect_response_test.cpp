#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <regex>
#include <string>

#include "protocol/errors.hpp"
#include "schema/codec.hpp"
#include "schema/database_error.hpp"
#include "server/middleware/defect_response.hpp"

using namespace lazycode;
using namespace lazycode::server::middleware::defect_response;

namespace {

schema::database_error::Cause storageFullCause() {
  using namespace schema::database_error;
  auto error = std::make_shared<Error>();
  error->kind = Error::Kind::sql;
  error->sql = SqlError{"Busy", DriverError{"database or disk is full", 13}};
  CauseReason reason;
  reason.kind = CauseReason::Kind::die;
  reason.error = std::move(error);
  return Cause{std::vector<CauseReason>{reason}};
}

schema::database_error::Cause opaqueCause() {
  using namespace schema::database_error;
  auto error = std::make_shared<Error>();
  error->kind = Error::Kind::opaque;
  error->message = "database or disk is full";
  CauseReason reason;
  reason.kind = CauseReason::Kind::die;
  reason.error = std::move(error);
  return Cause{std::vector<CauseReason>{reason}};
}

}  // namespace

TEST_CASE("defect-response replaces only Effect's empty 500 response", "[defect-response]") {
  const auto statusOk = apply(Input{200, "Empty", "GET", "/api/session/1", {}});
  REQUIRE_FALSE(statusOk.has_value());
  const auto declared = apply(Input{500, "Json", "GET", "/api/session/1", {}});
  REQUIRE_FALSE(declared.has_value());

  int refCalls = 0;
  const auto applied = apply(Input{500, "Empty", "GET", "/api/session/1", opaqueCause()}, [&refCalls] {
    ++refCalls;
    return "err_cafebabe";
  });
  REQUIRE(refCalls == 1);
  REQUIRE(applied.has_value());
  REQUIRE(applied->status == 500);
  REQUIRE(applied->error ==
          protocol::UnknownError{"Server failed to handle the request. Check server logs for details.", "err_cafebabe"});
  REQUIRE(applied->log.level == "ERROR");
  REQUIRE(applied->log.message == schema::Json("request failed"));
  REQUIRE(applied->log.annotations ==
          schema::Json{{"ref", "err_cafebabe"}, {"route", "GET /api/session/1"}});
  REQUIRE(schema::encodeValue<protocol::ApiErrorReason>(applied->error) ==
          schema::Json{{"_tag", "UnknownError"},
                       {"message", "Server failed to handle the request. Check server logs for details."},
                       {"ref", "err_cafebabe"}});

  // A storage failure is human-actionable, so its reason replaces the opaque
  // message, and the route query credentials are redacted in the log.
  const auto stored = apply(Input{500, "Empty", "POST",
                                  "/api/session/ses_1?ticket=1.secret&auth_token=b3BlbmNvZGU6c2VjcmV0",
                                  storageFullCause()});
  REQUIRE(stored.has_value());
  REQUIRE(stored->error.message == "Storage is full");
  REQUIRE(std::regex_match(*stored->error.ref, std::regex("^err_[0-9a-f]{8}$")));
  REQUIRE(stored->log.annotations ==
          schema::Json{{"ref", *stored->error.ref},
                       {"route", "POST /api/session/ses_1?ticket=REDACTED&auth_token=REDACTED"}});
}

TEST_CASE("defect-response redacts URL credentials like Effect UrlParams", "[defect-response]") {
  REQUIRE(redactUrl("/api/session/ses_1?ticket=1.secret&auth_token=b3BlbmNvZGU6c2VjcmV0&safe=value") ==
          "/api/session/ses_1?ticket=REDACTED&auth_token=REDACTED&safe=value");
  REQUIRE(redactUrl("https://user:password@example.test/path?safe=value") ==
          "https://REDACTED:REDACTED@example.test/path?safe=value");
  REQUIRE(redactUrl("http://opencode.local/api/session/1?%74icket=secret#frag") ==
          "http://opencode.local/api/session/1?%74icket=REDACTED#frag");
  REQUIRE(redactUrl("http://opencode.local/api/session/1") == "http://opencode.local/api/session/1");
  REQUIRE(redactUrl("/api/session/1?X-Amz-Signature=abc&X-Amz-Credential=def") ==
          "/api/session/1?X-Amz-Signature=REDACTED&X-Amz-Credential=REDACTED");
}
