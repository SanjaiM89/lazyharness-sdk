#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/session_command.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::session_command;

namespace {

prompt::AgentAttachment agentAttachment(const std::string &name) {
  return prompt::AgentAttachment{.name = name, .mention = std::nullopt};
}

}  // namespace

TEST_CASE("session command awaits activation then executes the registered command with its prompt",
          "[session-command]") {
  lazycode::util::command::Registry registry;
  std::vector<std::string> order;
  std::vector<lazycode::util::command::Invocation> calls;
  registry.transform([&](lazycode::util::command::Editor &editor) {
    editor.add(lazycode::util::command::Definition{
        .name = "goal",
        .description = "Manage the session goal",
        .execute =
            [&](const lazycode::util::command::Invocation &invocation) {
              order.push_back("execute");
              calls.push_back(invocation);
              return lazycode::Result<void, std::string>::ok();
            },
    });
  });

  ExecuteInput input;
  input.sessionID = "ses_test";
  input.command = "goal";
  input.text = "ship it";
  input.files = std::vector<prompt_input::FileAttachment>{
      prompt_input::FileAttachment{.uri = "file:///tmp/plan.md"}};
  input.agents = std::vector<prompt::AgentAttachment>{agentAttachment("build")};
  input.skills = std::vector<prompt_input::SkillAttachment>{
      prompt_input::SkillAttachment{.id = "effect", .mention = std::nullopt}};

  const auto result = execute(
      input, [&] { order.push_back("awaitActivation"); }, registry);
  REQUIRE(result.hasValue());
  CHECK(order == std::vector<std::string>{"awaitActivation", "execute"});

  REQUIRE(calls.size() == 1);
  CHECK(calls[0].sessionID == "ses_test");
  CHECK(calls[0].delivery == session_inbox::Delivery::steer);
  CHECK(calls[0].prompt.text == "ship it");
  REQUIRE(calls[0].prompt.files.has_value());
  CHECK(calls[0].prompt.files->at(0).uri == "file:///tmp/plan.md");
  REQUIRE(calls[0].prompt.agents.has_value());
  CHECK(calls[0].prompt.agents->at(0).name == "build");
  REQUIRE(calls[0].prompt.skills.has_value());
  CHECK(calls[0].prompt.skills->at(0).id == "effect");
}

TEST_CASE("session command passes an explicit delivery and propagates command errors", "[session-command]") {
  lazycode::util::command::Registry registry;
  bool activated = false;
  registry.transform([&](lazycode::util::command::Editor &editor) {
    editor.add(lazycode::util::command::Definition{
        .name = "fail",
        .description = std::nullopt,
        .execute = [](const lazycode::util::command::Invocation &) {
          return lazycode::Result<void, std::string>::err("command failed");
        },
    });
  });

  ExecuteInput input;
  input.sessionID = "ses_test";
  input.command = "fail";
  input.text = "";
  input.delivery = session_inbox::Delivery::queue;

  const auto failed = execute(input, [&] { activated = true; }, registry);
  CHECK(activated);
  REQUIRE_FALSE(failed.hasValue());
  const auto *executionError = std::get_if<lazycode::util::command::ExecutionError>(&failed.error());
  REQUIRE(executionError != nullptr);
  CHECK(executionError->command == "fail");
  CHECK(executionError->message == "command failed");

  input.command = "missing";
  const auto missing = execute(input, {}, registry);
  REQUIRE_FALSE(missing.hasValue());
  const auto *notFound = std::get_if<lazycode::util::command::NotFoundError>(&missing.error());
  REQUIRE(notFound != nullptr);
  CHECK(notFound->command == "missing");
  CHECK(notFound->message == "Command not found: missing");
}
