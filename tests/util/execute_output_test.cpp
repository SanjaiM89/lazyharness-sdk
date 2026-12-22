#include <catch2/catch_test_macros.hpp>

#include <string>

#include "util/execute_output.hpp"

using lazycode::util::ExecuteOutput;
using lazycode::util::formatExecuteOutput;

TEST_CASE("indents a JSON result", "[execute-output]") {
  const ExecuteOutput output = formatExecuteOutput(R"({"a":1,"b":[2]})");
  REQUIRE(output.json == std::optional<std::string>("{\n  \"a\": 1,\n  \"b\": [\n    2\n  ]\n}"));
  REQUIRE_FALSE(output.rest.has_value());
  REQUIRE(output.text == "{\n  \"a\": 1,\n  \"b\": [\n    2\n  ]\n}");
}

TEST_CASE("indents a JSON result followed by warnings and logs", "[execute-output]") {
  const ExecuteOutput output = formatExecuteOutput("[\"x\"]\n\nWarnings:\n- [unhandled] boom\n\nLogs:\nhi");
  REQUIRE(output.json == std::optional<std::string>("[\n  \"x\"\n]"));
  REQUIRE(output.rest == std::optional<std::string>("Warnings:\n- [unhandled] boom\n\nLogs:\nhi"));
  REQUIRE(output.text == "[\n  \"x\"\n]\n\nWarnings:\n- [unhandled] boom\n\nLogs:\nhi");
}

TEST_CASE("leaves other results as they are", "[execute-output]") {
  const ExecuteOutput output = formatExecuteOutput("exit 0\nok\n\nLogs:\nhi");
  REQUIRE_FALSE(output.json.has_value());
  REQUIRE(output.rest == std::optional<std::string>("Logs:\nhi"));
  REQUIRE(output.text == "exit 0\nok\n\nLogs:\nhi");

  const ExecuteOutput invalid = formatExecuteOutput("{not json");
  REQUIRE_FALSE(invalid.json.has_value());
  REQUIRE_FALSE(invalid.rest.has_value());
  REQUIRE(invalid.text == "{not json");
}

TEST_CASE("keeps output without a result line as it is", "[execute-output]") {
  REQUIRE(formatExecuteOutput("Logs:\nhi").text == "Logs:\nhi");
  REQUIRE(formatExecuteOutput("Warnings:\n- [unhandled] boom\n\nLogs:\nhi").text ==
          "Warnings:\n- [unhandled] boom\n\nLogs:\nhi");
}
