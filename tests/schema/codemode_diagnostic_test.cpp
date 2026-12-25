#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/codemode_diagnostic.hpp"
#include "schema/codemode_tool_error.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::codemode;

TEST_CASE("codemode diagnostic kinds cover every stable category", "[codemode-diagnostic]") {
  const std::vector<std::pair<std::string, DiagnosticKind>> cases{
      {"ParseError", DiagnosticKind::ParseError},
      {"UnsupportedSyntax", DiagnosticKind::UnsupportedSyntax},
      {"UnknownTool", DiagnosticKind::UnknownTool},
      {"InvalidToolInput", DiagnosticKind::InvalidToolInput},
      {"InvalidToolOutput", DiagnosticKind::InvalidToolOutput},
      {"InvalidDataValue", DiagnosticKind::InvalidDataValue},
      {"ToolCallLimitExceeded", DiagnosticKind::ToolCallLimitExceeded},
      {"TimeoutExceeded", DiagnosticKind::TimeoutExceeded},
      {"ToolFailure", DiagnosticKind::ToolFailure},
      {"ExecutionFailure", DiagnosticKind::ExecutionFailure},
      {"Truncated", DiagnosticKind::Truncated},
  };
  for (const auto &[text, kind] : cases) {
    CHECK(toString(kind) == text);
    CHECK(diagnosticKindFromString(text) == kind);
    CHECK(Codec<DiagnosticKind>::decode(Json(text)) == kind);
    CHECK(Codec<DiagnosticKind>::encode(kind) == text);
  }
  CHECK_FALSE(diagnosticKindFromString("Unknown").has_value());
  CHECK_THROWS_AS(Codec<DiagnosticKind>::decode(Json("Unknown")), DecodeFailure);
}

TEST_CASE("codemode diagnostics round-trip optional fields", "[codemode-diagnostic]") {
  const Diagnostic plain{
      .kind = DiagnosticKind::ParseError,
      .message = "SyntaxError: unexpected token",
      .location = std::nullopt,
      .suggestions = std::nullopt,
  };
  const Json plainJson = encodeValue(plain);
  CHECK(plainJson == Json{{"kind", "ParseError"}, {"message", "SyntaxError: unexpected token"}});
  CHECK(decode<Diagnostic>(plainJson).value() == plain);

  const Diagnostic rich{
      .kind = DiagnosticKind::InvalidToolInput,
      .message = "Bad input",
      .location = Location{.line = 2, .column = 7.5},
      .suggestions = std::vector<std::string>{"try args: { id: 1 }"},
  };
  const Json richJson =
      Json{{"kind", "InvalidToolInput"},
           {"message", "Bad input"},
           {"location", Json{{"line", 2}, {"column", 7.5}}},
           {"suggestions", Json::array({"try args: { id: 1 }"})}};
  CHECK(encodeValue(rich) == richJson);
  const auto decoded = decode<Diagnostic>(richJson);
  REQUIRE(decoded.hasValue());
  CHECK(decoded.value() == rich);

  CHECK_FALSE(decode<Diagnostic>(Json{{"kind", "ParseError"}, {"message", "x"}, {"location", nullptr}}).hasValue());
  CHECK_FALSE(decode<Diagnostic>(Json{{"kind", "ParseError"}}).hasValue());
  CHECK_FALSE(decode<Location>(Json{{"line", 1}}).hasValue());
}

TEST_CASE("codemode diagnostic normalizes made-up kinds to ExecutionFailure", "[codemode-diagnostic]") {
  const Diagnostic madeUp = diagnostic(DiagnosticInput{
      .kind = "HostMadeUp",
      .message = "boom",
      .location = Location{.line = 1, .column = 2},
      .suggestions = std::vector<std::string>{"retry"},
  });
  CHECK(madeUp.kind == DiagnosticKind::ExecutionFailure);
  CHECK(madeUp.message == "boom");
  REQUIRE(madeUp.location.has_value());
  CHECK(madeUp.location->line == 1);
  CHECK(madeUp.location->column == 2);
  REQUIRE(madeUp.suggestions.has_value());
  CHECK(*madeUp.suggestions == std::vector<std::string>{"retry"});

  const Diagnostic known = diagnostic(DiagnosticInput{.kind = "TimeoutExceeded", .message = "slow"});
  CHECK(known.kind == DiagnosticKind::TimeoutExceeded);
  CHECK(known.message == "slow");
  CHECK_FALSE(known.location.has_value());
  CHECK_FALSE(known.suggestions.has_value());
}

TEST_CASE("codemode tool errors encode their tag and optional arbitrary cause", "[codemode-diagnostic]") {
  const Json noneJson = encodeValue(toolError("Unable to update todos"));
  CHECK(noneJson == Json{{"_tag", "ToolError"}, {"message", "Unable to update todos"}});
  const auto none = decode<ToolError>(noneJson);
  REQUIRE(none.hasValue());
  CHECK(none.value() == toolError("Unable to update todos"));
  CHECK_FALSE(none.value().cause.has_value());

  const Json nullCauseJson = encodeValue(toolError("Refused", Json(nullptr)));
  CHECK(nullCauseJson == Json{{"_tag", "ToolError"}, {"message", "Refused"}, {"cause", nullptr}});
  const auto nullCause = decode<ToolError>(nullCauseJson);
  REQUIRE(nullCause.hasValue());
  REQUIRE(nullCause.value().cause.has_value());
  CHECK(*nullCause.value().cause == Json(nullptr));

  const Json errorCauseJson = encodeValue(toolError("Request failed", Json{{"name", "TypeError"}, {"message", "failed"}}));
  CHECK(errorCauseJson == Json{{"_tag", "ToolError"},
                               {"message", "Request failed"},
                               {"cause", Json{{"name", "TypeError"}, {"message", "failed"}}}});
  CHECK(decode<ToolError>(errorCauseJson).value() ==
        toolError("Request failed", Json{{"name", "TypeError"}, {"message", "failed"}}));

  CHECK_FALSE(decode<ToolError>(Json{{"_tag", "Other"}, {"message", "x"}}).hasValue());
  CHECK_FALSE(decode<ToolError>(Json{{"_tag", "ToolError"}}).hasValue());
}
