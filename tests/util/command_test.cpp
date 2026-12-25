#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>
#include <vector>

#include "util/command.hpp"

using namespace lazycode;
using namespace lazycode::util::command;

TEST_CASE("registers and executes callback commands", "[command]") {
  Registry command;
  std::vector<Invocation> calls;
  command.transform([&](Editor &editor) {
    editor.add(Definition{
        "goal",
        "Manage the session goal",
        [&](const Invocation &input) {
          calls.push_back(input);
          return Result<void, std::string>::ok();
        },
    });
  });

  REQUIRE(command.get("goal") == schema::command::Info{"goal", "Manage the session goal"});
  Invocation invocation;
  invocation.sessionID = "ses_test";
  invocation.prompt.text = "ship it";
  invocation.prompt.files = std::vector<schema::prompt_input::FileAttachment>{
      schema::prompt_input::FileAttachment{"file:///tmp/plan.md"}};
  invocation.delivery = schema::session_inbox::Delivery::steer;
  REQUIRE(command.execute("goal", invocation).hasValue());
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].sessionID == invocation.sessionID);
  REQUIRE(calls[0].prompt.text == invocation.prompt.text);
  REQUIRE(calls[0].prompt.files == invocation.prompt.files);
  REQUIRE(calls[0].delivery == invocation.delivery);
}

TEST_CASE("replaces commands with later definitions", "[command]") {
  Registry command;
  command.transform([&](Editor &editor) {
    editor.add(Definition{"goal", "First", [](const Invocation &) { return Result<void, std::string>::ok(); }});
    editor.add(Definition{"goal", "Second", [](const Invocation &) { return Result<void, std::string>::ok(); }});
  });

  REQUIRE(command.list() == std::vector<schema::command::Info>{schema::command::Info{"goal", "Second"}});
}

TEST_CASE("returns callback error messages without stack traces", "[command]") {
  Registry command;
  command.transform([&](Editor &editor) {
    editor.add(Definition{"fail", std::nullopt, [](const Invocation &) {
                  return Result<void, std::string>::err("command failed");
                }});
  });

  Invocation invocation;
  invocation.sessionID = "ses_test";
  invocation.prompt.text = "";
  invocation.delivery = schema::session_inbox::Delivery::steer;
  auto result = command.execute("fail", invocation);
  REQUIRE_FALSE(result.hasValue());
  const auto *error = std::get_if<ExecutionError>(&result.error());
  REQUIRE(error != nullptr);
  REQUIRE(error->command == "fail");
  REQUIRE(error->message == "command failed");
}

TEST_CASE("reports missing commands as NotFoundError", "[command]") {
  Registry command;
  Invocation invocation;
  auto result = command.execute("missing", invocation);
  REQUIRE_FALSE(result.hasValue());
  const auto *error = std::get_if<NotFoundError>(&result.error());
  REQUIRE(error != nullptr);
  REQUIRE(error->command == "missing");
  REQUIRE(error->message == "Command not found: missing");
}

TEST_CASE("parses command arguments preserving quoted words and image placeholders", "[command]") {
  REQUIRE(parseArguments("ship it \"now please\" 'quoted arg'") ==
          std::vector<std::string>{"ship", "it", "now please", "quoted arg"});
  REQUIRE(parseArguments("[Image 12] describe") == std::vector<std::string>{"[Image 12]", "describe"});
  REQUIRE(parseArguments("[image  3]x don't") == std::vector<std::string>{"[image  3]", "x", "don't"});
  REQUIRE(parseArguments("\"a\"b c") == std::vector<std::string>{"\"a\"b", "c"});
  REQUIRE(parseArguments("  spaced\tout \n") == std::vector<std::string>{"spaced", "out"});
}
