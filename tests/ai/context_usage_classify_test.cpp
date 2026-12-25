#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "ai/context_usage_classify.hpp"
#include "util/js_text.hpp"

using namespace lazycode::ai::context_usage_classify;

namespace {

using Json = nlohmann::json;
using lazycode::schema::session_message::Metadata;
using lazycode::schema::session_message::System;
using lazycode::schema::session_message::Synthetic;

GlobalPaths paths() { return GlobalPaths{"/home/user", "/home/user/.config/opencode"}; }

Synthetic synthetic(const std::string &text, Metadata metadata, std::optional<std::string> description = std::nullopt) {
  Synthetic message;
  message.text = text;
  message.description = std::move(description);
  message.base.metadata = std::move(metadata);
  return message;
}

System system(const std::string &text, Metadata metadata) {
  System message;
  message.text = text;
  message.base.metadata = std::move(metadata);
  return message;
}

}  // namespace

TEST_CASE("context usage classify estimates tokens and prompt density", "[context-usage-classify]") {
  REQUIRE(estimateTokens(0) == 0);
  REQUIRE(estimateTokens(-10) == 0);
  REQUIRE(estimateTokens(2) == 1);
  REQUIRE(estimateTokens(5) == 1);
  REQUIRE(estimateTokens(100) == 25);
  REQUIRE(estimateTokens(7, 3.5) == 2);
  REQUIRE(estimateTokens(100, 3.5) == 29);

  REQUIRE(promptCharsPerToken("core/codemode") == 3.5);
  REQUIRE(promptCharsPerToken("tool/bash") == 3.5);
  REQUIRE(promptCharsPerToken("api/info") == 3.5);
  REQUIRE(promptCharsPerToken("core/instructions") == 4.0);
  REQUIRE(promptCharsPerToken("") == 4.0);
}

TEST_CASE("context usage classify recognizes global agents paths and source buckets", "[context-usage-classify]") {
  REQUIRE(isGlobalAgentsPath("/home/user/.config/opencode/AGENTS.md", paths()));
  REQUIRE(isGlobalAgentsPath("/HOME/USER/.CONFIG/OPENCODE/agents/\\AGENTS.md/", paths()));
  REQUIRE(isGlobalAgentsPath("/home/user/.config/opencode/agents/x.md", paths()));
  REQUIRE(isGlobalAgentsPath("/home/user/.agents/AGENTS.md", paths()));
  REQUIRE_FALSE(isGlobalAgentsPath("/home/user/project/AGENTS.md", paths()));
  REQUIRE_FALSE(isGlobalAgentsPath("/home/user/project/.config/opencode/AGENTS.md", paths()));
  REQUIRE_FALSE(isGlobalAgentsPath("", paths()));

  REQUIRE(bucketForSource("core/codemode") == BucketID::cm_catalog);
  REQUIRE(bucketForSource("core/codemode-agents") == BucketID::cm_catalog);
  REQUIRE(bucketForSource("core/mcp-guidance") == BucketID::mcp);
  REQUIRE(bucketForSource("core/skill-guidance") == BucketID::skills);
  REQUIRE(bucketForSource("core/instructions") == BucketID::agents_local);
  REQUIRE(bucketForSource("core/cwd-instructions") == BucketID::agents_local);
  REQUIRE(bucketForSource("core/other") == BucketID::baseline);
}

TEST_CASE("context usage classify classifies tool calls", "[context-usage-classify]") {
  SECTION("execute") {
    const Json filesMeta = {{"toolCalls", {{{"tool", "read"}, {"input", {{"path", "src/a.ts"}}}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), filesMeta) ==
            ToolClassification{BucketID::files, "src/a.ts", false});
    const Json emptyPath = {{"toolCalls", {{{"tool", "grep"}, {"input", Json::object()}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), emptyPath) ==
            ToolClassification{BucketID::files, "execute", false});

    const Json shellMeta = {{"toolCalls",
                             {{{"tool", "bash"}, {"input", {{"command", "  ls   -la \n /tmp  "}}}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), shellMeta) ==
            ToolClassification{BucketID::shell, "ls -la /tmp", false});
    const Json emptyCmd = {{"toolCalls", {{{"tool", "shell"}, {"input", Json::object()}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), emptyCmd) ==
            ToolClassification{BucketID::shell, "shell", false});

    const Json mixed = {{"toolCalls",
                         {{{"tool", "read"}, {"input", {{"path", "a.ts"}}}},
                          {{"tool", "bash"}, {"input", {{"command", "ls"}}}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), mixed) ==
            ToolClassification{BucketID::codemode, "execute (read)", true});
    const Json custom = {{"toolCalls", {{{"tool", "custom.ping"}, {"input", Json::object()}}}}};
    REQUIRE(classifyToolCall("execute", Json::object(), custom) ==
            ToolClassification{BucketID::codemode, "execute (custom.ping)", true});
    REQUIRE(classifyToolCall("execute", Json::object(), Json::object()) ==
            ToolClassification{BucketID::codemode, "execute", true});
    REQUIRE(classifyToolCall("execute", Json::object(), Json::array()) ==
            ToolClassification{BucketID::codemode, "execute", true});
  }
  SECTION("direct tools") {
    REQUIRE(classifyToolCall("skill", {{"id", "pdf"}}, Json()) ==
            ToolClassification{BucketID::skills, "pdf", false});
    REQUIRE(classifyToolCall("skill", Json(), Json()) == ToolClassification{BucketID::skills, "skill", false});
    REQUIRE(classifyToolCall("subagent", {{"description", "  find\n files "}}, Json()) ==
            ToolClassification{BucketID::agents, "find files", false});
    REQUIRE(classifyToolCall("task", Json(), Json()) == ToolClassification{BucketID::agents, "task", false});
    REQUIRE(classifyToolCall("read", {{"path", "/a"}}, Json()) ==
            ToolClassification{BucketID::files, "/a", false});
    REQUIRE(classifyToolCall("list", {{"filePath", "/b"}}, Json()) ==
            ToolClassification{BucketID::files, "/b", false});
    REQUIRE(classifyToolCall("glob", {{"pattern", "**/*.ts"}}, Json()) ==
            ToolClassification{BucketID::files, "**/*.ts", false});
    REQUIRE(classifyToolCall("edit", Json::array(), Json()) == ToolClassification{BucketID::files, "edit", false});
    REQUIRE(classifyToolCall("shell", {{"command", "echo ok"}}, Json()) ==
            ToolClassification{BucketID::shell, "echo ok", false});
    REQUIRE(classifyToolCall("bash", Json(), Json()) == ToolClassification{BucketID::shell, "shell", false});
    REQUIRE(classifyToolCall("webfetch", Json(), Json()) ==
            ToolClassification{BucketID::codemode, "webfetch", true});
  }
}

TEST_CASE("context usage classify truncates compacted command labels", "[context-usage-classify]") {
  const std::string longCommand(60, 'x');
  REQUIRE(classifyToolCall("shell", {{"command", longCommand}}, Json()).label == std::string(48, 'x'));
  // UTF-16 slicing: an emoji counts as two units.
  std::string emoji = "a";
  for (int i = 0; i < 30; i++) emoji += "\xF0\x9F\x98\x80";
  const std::string label = classifyToolCall("shell", {{"command", emoji}}, Json()).label;
  REQUIRE(label.starts_with("a"));
  REQUIRE(lazycode::util::jsLength(label) == 48);
}

TEST_CASE("context usage classify synthetic messages", "[context-usage-classify]") {
  SECTION("instruction files single") {
    const auto out = classifySynthetic(
        synthetic("abcdefgh", Metadata{{"instruction", {{"paths", Json::array({"/home/user/project/AGENTS.md"})}}}}),
        paths());
    REQUIRE(out == std::vector<Classification>{
                       {BucketID::agents_local, "/home/user/project/AGENTS.md", 8, 2}});
  }
  SECTION("instruction files split and global classification") {
    const std::string text =
        "first block\n\nInstructions from: second\n\nInstructions from: third long block";
    const auto out = classifySynthetic(
        synthetic(text, Metadata{{"instruction",
                                  {{"paths", Json::array({"/home/user/.config/opencode/AGENTS.md",
                                                          "/home/user/project/AGENTS.md",
                                                          "/home/user/.claude/CLAUDE.md"})}}}}),
        paths());
    REQUIRE(out.size() == 3);
    REQUIRE(out[0].cat == BucketID::agents_global);
    REQUIRE(out[0].label == "/home/user/.config/opencode/AGENTS.md");
    REQUIRE(out[0].chars == 11);
    REQUIRE(out[0].est == 3);
    REQUIRE(out[1].cat == BucketID::agents_local);
    REQUIRE(out[1].chars == 25);
    REQUIRE(out[1].est == 6);
    REQUIRE(out[2].cat == BucketID::agents_global);
    REQUIRE(out[2].chars == 35);
    REQUIRE(out[2].est == 9);
  }
  SECTION("instruction files mismatch falls back to shared length") {
    const std::string text = "abcdefghij";
    const auto out = classifySynthetic(
        synthetic(text, Metadata{{"instruction",
                                  {{"paths", Json::array({"/project/a", "/project/b", "/project/c"})}}}}),
        paths());
    REQUIRE(out.size() == 3);
    for (const auto &item : out) {
      REQUIRE(item.chars == 3);
      REQUIRE(item.est == 1);
    }
  }
  SECTION("synthetic source and descriptions") {
    REQUIRE(classifySynthetic(synthetic("hello world", Metadata{{"source", "subagent"}}), paths()) ==
            std::vector<Classification>{{BucketID::agents, "subagent", 11, 3}});
    REQUIRE(classifySynthetic(synthetic("abcdefgh", Metadata{{"source", "codemode"}}), paths()) ==
            std::vector<Classification>{{BucketID::codemode, "codemode", 8, 2}});
    REQUIRE(classifySynthetic(synthetic("abcdefgh", Metadata{{"source", "shell"}}, "Run"), paths()) ==
            std::vector<Classification>{{BucketID::shell, "Run", 8, 2}});
    REQUIRE(classifySynthetic(synthetic("abcdefgh", Metadata{{"source", "custom"}}), paths()) ==
            std::vector<Classification>{{BucketID::notices, "custom notice", 8, 2}});
    REQUIRE(classifySynthetic(synthetic("abcd", Metadata{}), paths()) ==
            std::vector<Classification>{{BucketID::notices, "notice", 4, 1}});
    REQUIRE(classifySynthetic(synthetic("", Metadata{{"source", "subagent"}}, ""), paths()) ==
            std::vector<Classification>{{BucketID::agents, "subagent", 0, 0}});
  }
}

TEST_CASE("context usage classify routes system updates", "[context-usage-classify]") {
  REQUIRE(routeSystemUpdate(system("", Metadata{})).empty());
  REQUIRE(routeSystemUpdate(system("hello", Metadata{})) ==
          std::vector<SystemUpdateRoute>{{"", BucketID::notices, 5, 1}});
  REQUIRE(routeSystemUpdate(system("hello", Metadata{{"instructionSources", Json::array({3, "", "tool/read"})}})) ==
          std::vector<SystemUpdateRoute>{{"tool/read", BucketID::baseline, 5, 1}});
  REQUIRE(routeSystemUpdate(system("1234567", Metadata{{"instructionSources", Json::array({"core/codemode"})}})) ==
          std::vector<SystemUpdateRoute>{{"core/codemode", BucketID::cm_catalog, 7, 2}});
  REQUIRE(routeSystemUpdate(system("1234567", Metadata{{"instructionSources", "core/codemode"}})).size() == 1);
  REQUIRE(routeSystemUpdate(system("1234567", Metadata{{"instructionSources", "core/codemode"}}))[0].source.empty());
}
