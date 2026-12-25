#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

#include "util/codemode_input_blocks.hpp"

using namespace lazycode::util::codemode_input_blocks;

namespace {

ParseSuccess parsedOk() {
  auto parsed = parse("// @input: script <<'EOF'\ncat <<EOF\nEOF\necho done\nEOF");
  REQUIRE(std::holds_alternative<ParseSuccess>(parsed));
  return std::get<ParseSuccess>(parsed);
}

const std::string hint =
    "Line 5 equals the tag of the input block opened at line 1; if the block ended early before line 5, pick a tag the text doesn't contain.";

}  // namespace

TEST_CASE("puts the hint before the stack line a syntax error ends with", "[codemode-input-blocks]") {
  const auto parsed = parsedOk();
  REQUIRE(parsed.inputs.has_value());
  REQUIRE(parsed.inputs->at("script") == "cat <<EOF");
  REQUIRE(parsed.code == "\n\n\necho done\nEOF");
  REQUIRE(parsed.collision == Collision{5, 1});
  const Diagnostic error{"ParseError",
                         "SyntaxError: Unexpected token. Code must be plain JavaScript written as a program body.\n    at <program>:4:6",
                         Location{4, 6}};
  REQUIRE(explain(parsed, error).message ==
          "SyntaxError: Unexpected token. Code must be plain JavaScript written as a program body. " + hint +
              "\n    at <program>:4:6");
}

TEST_CASE("appends the hint to a message with no stack line", "[codemode-input-blocks]") {
  const auto parsed = parsedOk();
  const Diagnostic error{"ParseError", "SyntaxError: Unexpected token", std::nullopt};
  REQUIRE(explain(parsed, error).message == "SyntaxError: Unexpected token. " + hint);
}

TEST_CASE("parses input blocks and reports diagnostics", "[codemode-input-blocks]") {
  const auto simple = parse("echo hi");
  REQUIRE(std::holds_alternative<ParseSuccess>(simple));
  const auto &ok = std::get<ParseSuccess>(simple);
  REQUIRE(ok.code == "echo hi");
  REQUIRE(!ok.inputs.has_value());
  REQUIRE(!ok.collision.has_value());

  const auto duplicate = parse("// @input: a <<EOF\nx\nEOF\n// @input: a <<EOF\ny\nEOF");
  REQUIRE(std::holds_alternative<ParseFailure>(duplicate));
  REQUIRE(std::get<ParseFailure>(duplicate).error.kind == "ParseError");
  REQUIRE(std::get<ParseFailure>(duplicate).error.message.starts_with(
      "SyntaxError: duplicate input block name \"a\"\n    at <program>:4:1"));

  const auto unclosed = parse("// @input: a <<EOF\nx");
  REQUIRE(std::holds_alternative<ParseFailure>(unclosed));
  REQUIRE(std::get<ParseFailure>(unclosed).error.message.starts_with(
      "SyntaxError: input block \"a\" has no closing EOF line\n    at <program>:1:1"));

  // After program code starts, an unclosed opener is a plain comment.
  const auto comment = parse("echo hi\n// @input: a <<EOF\nx");
  REQUIRE(std::holds_alternative<ParseSuccess>(comment));
  const auto &commented = std::get<ParseSuccess>(comment);
  REQUIRE(commented.code == "echo hi\n// @input: a <<EOF\nx");
  REQUIRE(!commented.inputs.has_value());
}
