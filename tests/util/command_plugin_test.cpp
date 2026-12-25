#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "util/command.hpp"
#include "util/command_plugin.hpp"
#include "util/command_templates.hpp"

using namespace lazycode;
using namespace lazycode::util;
using namespace lazycode::util::command_plugin;

namespace {

command::Invocation invocation(const std::string &text,
                               std::optional<std::vector<schema::prompt_input::FileAttachment>> files = std::nullopt,
                               schema::session_inbox::Delivery delivery = schema::session_inbox::Delivery::steer) {
  command::Invocation value;
  value.sessionID = "ses_test";
  value.prompt.text = text;
  value.prompt.files = std::move(files);
  value.delivery = delivery;
  return value;
}

std::string replaceAll(std::string text, const std::string &needle, const std::string &value) {
  size_t at = 0;
  while ((at = text.find(needle, at)) != std::string::npos) {
    text.replace(at, needle.size(), value);
    at += value.size();
  }
  return text;
}

std::string expected(const std::string_view templateText, const std::string &directory, const std::string &input) {
  return replaceAll(replaceAll(std::string(templateText), "${path}", directory), "$ARGUMENTS", input);
}

}  // namespace

TEST_CASE("registers built-in init and review commands", "[command-plugin]") {
  command::Registry registry;
  std::vector<SessionPrompt> prompts;
  InstallOptions options;
  options.directory = "/repo";
  options.sessionPrompt = [&prompts](const SessionPrompt &input) {
    prompts.push_back(input);
    return Result<void, std::string>::ok();
  };
  install(registry, options);

  const auto init = registry.get("init");
  REQUIRE(init.has_value());
  REQUIRE(init->name == "init");
  REQUIRE(init->description == std::optional<std::string>("guided AGENTS.md setup"));
  const auto review = registry.get("review");
  REQUIRE(review.has_value());
  REQUIRE(review->name == "review");
  REQUIRE(review->description ==
          std::optional<std::string>("review changes [commit|branch|pr], defaults to uncommitted"));

  REQUIRE(registry
              .execute("init", invocation("extra context",
                                          std::vector<schema::prompt_input::FileAttachment>{
                                              schema::prompt_input::FileAttachment{"file:///tmp/context.md"}},
                                          schema::session_inbox::Delivery::queue))
              .hasValue());
  REQUIRE(registry.execute("review", invocation("  branch $& $$ $` $'  ")).hasValue());
  REQUIRE(registry.execute("init", invocation("")).hasValue());
  REQUIRE(registry.execute("review", invocation("   ")).hasValue());

  REQUIRE(prompts.size() == 4);
  REQUIRE(prompts[0].sessionID == "ses_test");
  REQUIRE(prompts[0].prompt.text ==
          expected(command_templates::INITIALIZE, "/repo", "extra context"));
  REQUIRE(prompts[0].prompt.files ==
          std::optional<std::vector<schema::prompt_input::FileAttachment>>(std::vector<
              schema::prompt_input::FileAttachment>{schema::prompt_input::FileAttachment{"file:///tmp/context.md"}}));
  REQUIRE(prompts[0].delivery == schema::session_inbox::Delivery::queue);

  REQUIRE(prompts[1].prompt.text ==
          expected(command_templates::REVIEW, "/repo", "branch $& $$ $` $'"));
  REQUIRE_FALSE(prompts[1].prompt.files.has_value());
  REQUIRE(prompts[1].delivery == schema::session_inbox::Delivery::steer);

  REQUIRE(prompts[2].prompt.text == expected(command_templates::INITIALIZE, "/repo", ""));
  REQUIRE_FALSE(prompts[2].prompt.files.has_value());
  REQUIRE(prompts[2].delivery == schema::session_inbox::Delivery::steer);

  REQUIRE(prompts[3].prompt.text == expected(command_templates::REVIEW, "/repo", ""));
  REQUIRE_FALSE(prompts[3].prompt.files.has_value());
  REQUIRE(prompts[3].delivery == schema::session_inbox::Delivery::steer);
}

TEST_CASE("sends an MCP prompt's embedded text and explains missing or rejected arguments (#55181, #52446)",
          "[command-plugin]") {
  command::Registry registry;
  std::vector<std::string> prompts;
  std::vector<std::map<std::string, std::string>> requested;
  InstallOptions options;
  options.directory = "/repo";
  options.sessionPrompt = [&prompts](const SessionPrompt &input) {
    prompts.push_back(input.prompt.text);
    return Result<void, std::string>::ok();
  };
  options.mcp.prompts = [] {
    McpPrompt prompt;
    prompt.server = "docs";
    prompt.name = "explain";
    prompt.arguments = {PromptArgument{"topic", true}, PromptArgument{"depth", false}};
    return std::vector<McpPrompt>{prompt};
  };
  options.mcp.prompt = [&requested](const McpPromptRequest &input) -> Result<std::optional<PromptResult>, std::string> {
    requested.push_back(input.args);
    const auto topic = input.args.find("topic");
    if (topic != input.args.end() && topic->second == "rejected") {
      return Result<std::optional<PromptResult>, std::string>::err("Invalid topic");
    }
    PromptResult result;
    result.messages = {
        Message{"user", Content{Content::Kind::text, "Explain this file:"}},
        Message{"user", Content{Content::Kind::resourceText, "the guide"}},
        Message{"user", Content{Content::Kind::resourceBinary, ""}},
    };
    return Result<std::optional<PromptResult>, std::string>::ok(std::optional<PromptResult>(result));
  };
  install(registry, options);

  const auto run = [&](const std::string &text) {
    return registry.execute("docs:explain", invocation(text));
  };

  REQUIRE(run("files").hasValue());
  REQUIRE(prompts == std::vector<std::string>{"Explain this file:\nthe guide"});
  REQUIRE(requested ==
          std::vector<std::map<std::string, std::string>>{std::map<std::string, std::string>{{"topic", "files"}}});

  const auto missing = run("");
  REQUIRE_FALSE(missing.hasValue());
  const auto *missingError = std::get_if<command::ExecutionError>(&missing.error());
  REQUIRE(missingError != nullptr);
  REQUIRE(missingError->message == "/docs:explain needs topic. Usage: /docs:explain <topic> [depth]");

  const auto rejected = run("rejected");
  REQUIRE_FALSE(rejected.hasValue());
  const auto *rejectedError = std::get_if<command::ExecutionError>(&rejected.error());
  REQUIRE(rejectedError != nullptr);
  REQUIRE(rejectedError->message == "MCP prompt docs:explain failed: Invalid topic");
  REQUIRE(requested ==
          std::vector<std::map<std::string, std::string>>{std::map<std::string, std::string>{{"topic", "files"}},
                                                          std::map<std::string, std::string>{{"topic", "rejected"}}});
}
