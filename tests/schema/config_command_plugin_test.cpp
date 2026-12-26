#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/config_command_plugin.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_command_plugin;

namespace {

std::string markdown(const std::string &frontmatter, const std::string &body) {
  return "---\n" + frontmatter + "\n---\n" + body;
}

std::string evaluated(const std::string &template_, const std::string &input,
                      const ShellRunner &shell = {}) {
  const auto result = evaluateTemplate(template_, input, shell);
  REQUIRE(result.hasValue());
  return result.value();
}

}  // namespace

TEST_CASE("Markdown command merges a separate legacy variant", "[config-command-plugin]") {
  const auto command = decode("/config", "/config/commands/probe.md",
                              markdown("model: example/chat\nvariant: high", "Probe."));
  REQUIRE(command.has_value());
  CHECK(command->name == "probe");
  CHECK(command->info.template_ == "Probe.");
  CHECK(command->info.model ==
        std::optional<config::model::Selection>(config::model::Selection{"example", "chat", "high"}));
}

TEST_CASE("Markdown command keeps an embedded variant over a separate one", "[config-command-plugin]") {
  const auto command = decode("/config", "/config/commands/probe.md",
                              markdown("model: example/chat#low\nvariant: high", "Probe."));
  REQUIRE(command.has_value());
  CHECK(command->name == "probe");
  CHECK(command->info.model ==
        std::optional<config::model::Selection>(config::model::Selection{"example", "chat", "low"}));
}

TEST_CASE("loads inline and file-based commands in config order", "[config-command-plugin]") {
  const Scan scan = [](const std::string &directory, const std::string &pattern) {
    CHECK(pattern == "{command,commands}/**/*.md");
    return std::vector<std::string>{
        directory + "/commands/review.md",
        directory + "/commands/empty.md",
        directory + "/commands/nested/docs.md",
        directory + "/commands/bad.md",
    };
  };
  const std::string directory = "/config";
  const ReadFile read = [&](const std::string &filepath) -> std::optional<std::string> {
    if (filepath.ends_with("/review.md")) {
      return markdown("description: File review\nagent: reviewer\nmodel: anthropic/claude#high\nsubtask: true",
                      "Review files");
    }
    if (filepath.ends_with("/nested/docs.md")) return "Write docs";
    if (filepath.ends_with("/empty.md")) return "";
    if (filepath.ends_with("/bad.md")) return "---\nsubagent: maybe\n---\nBroken";
    return std::nullopt;
  };
  const std::vector<MarkdownCommand> loaded = loadDirectory(directory, scan, read);
  REQUIRE(loaded.size() == 3);
  CHECK(loaded[0].name == "empty");
  CHECK(loaded[0].info.template_.empty());
  CHECK(loaded[1].name == "nested/docs");
  CHECK(loaded[1].info.template_ == "Write docs");
  CHECK(loaded[2].name == "review");
  CHECK(loaded[2].info.description == std::optional<std::string>("File review"));
  CHECK(loaded[2].info.agent == std::optional<std::string>("reviewer"));
  CHECK(loaded[2].info.model == std::optional<config::model::Selection>(
                                    config::model::Selection{"anthropic", "claude", "high"}));
  CHECK(loaded[2].info.subtask == std::optional<bool>(true));
  CHECK(loaded[2].info.template_ == "Review files");
}

TEST_CASE("command directory loading skips failures and uses command prefixes", "[config-command-plugin]") {
  const Scan scan = [](const std::string &directory, const std::string &) {
    return std::vector<std::string>{directory + "/command/a.md", directory + "/command/sub/b.md"};
  };
  const ReadFile read = [](const std::string &filepath) -> std::optional<std::string> {
    if (filepath.ends_with("/a.md")) return "A";
    if (filepath.ends_with("/b.md")) return "  B \n";
    return std::nullopt;
  };
  const std::vector<MarkdownCommand> loaded = loadDirectory("C:\\config", scan, read);
  REQUIRE(loaded.size() == 2);
  CHECK(loaded[0].name == "a");
  CHECK(loaded[1].name == "sub/b");
  CHECK(loaded[1].info.template_ == "B");

  const Scan failing = [](const std::string &, const std::string &) -> std::vector<std::string> {
    throw std::runtime_error("scan failed");
  };
  CHECK(loadDirectory("/config", failing).empty());
}

TEST_CASE("interpolates command templates with the upstream literal cases", "[config-command-plugin]") {
  struct Case {
    std::string template_;
    std::string input;
    std::string expected;
  };
  const std::vector<Case> cases = {
      {"Explain $ARGUMENTS.", "$&", "Explain $&."},
      {"Explain $1.", "\"$&\"", "Explain $&."},
      {"Explain.", "$&", "Explain.\n\n$&"},
      {"Explain $ARGUMENTS.", "$$", "Explain $$."},
      {"Explain $1.", "\"$$\"", "Explain $$."},
      {"Explain.", "$$", "Explain.\n\n$$"},
      {"Explain $ARGUMENTS.", "", "Explain ."},
      {"Explain $ARGUMENTS.", "alpha beta", "Explain alpha beta."},
      {"Explain $ARGUMENTS.", "\"alpha beta\"", "Explain \"alpha beta\"."},
      {"Explain $ARGUMENTS.", "$1", "Explain $1."},
      {"Explain $ARGUMENTS.", "$<name>", "Explain $<name>."},
      {"First $1. Rest $2.", "\"alpha beta\" gamma delta", "First alpha beta. Rest gamma delta."},
      {"Run awk '{print $0}' on $1.", "app.log", "Run awk '{print $0}' on app.log."},
      {"Run awk '{print $0}'.", "app.log", "Run awk '{print $0}'.\n\napp.log"},
      {"First $1. Rest $2.", "\"$ARGUMENTS\" tail", "First $ARGUMENTS. Rest tail."},
      {"$ARGUMENTS / $ARGUMENTS", "$& $$", "$& $$ / $& $$"},
      {"Fix $1 in $2.", "it's src/app.ts", "Fix it's in src/app.ts."},
      {"Fix $1 in $2.", "O'Brien src/app.ts", "Fix O'Brien in src/app.ts."},
      {"Review $1. Rest $2.", "don't touch the user's config", "Review don't. Rest touch the user's config."},
      {"First $1. Rest $2.", "'alpha beta' gamma", "First alpha beta. Rest gamma."},
  };
  for (const auto &item : cases) {
    CHECK(evaluated(item.template_, item.input) == item.expected);
  }
}

TEST_CASE("shell interpolation runs matches in order and wraps failures", "[config-command-plugin]") {
  std::vector<std::string> calls;
  const ShellRunner shell = [&](const std::string &source) -> lazycode::Result<std::string, std::string> {
    calls.push_back(source);
    if (source == "bad") return lazycode::Result<std::string, std::string>::err("boom");
    return lazycode::Result<std::string, std::string>::ok("<" + source + ">");
  };
  CHECK(evaluated("Review $ARGUMENTS: !`printf ready`", "changes", shell) == "Review changes: <printf ready>");
  CHECK(calls == std::vector<std::string>{"printf ready"});

  calls.clear();
  CHECK(evaluated("!`one` and $1 and !`two`", "arg", shell) == "<one> and arg and <two>");
  CHECK(calls == std::vector<std::string>{"one", "two"});

  const auto failed = evaluateTemplate("!`bad`", "", shell);
  REQUIRE_FALSE(failed.hasValue());
  CHECK(failed.error() == "Shell interpolation failed for \"bad\": boom");

  const auto noRunner = evaluateTemplate("!`printf ready`", "");
  REQUIRE_FALSE(noRunner.hasValue());
  CHECK(noRunner.error() == "Shell interpolation failed for \"printf ready\": shell runner unavailable");

  calls.clear();
  CHECK(evaluated("No shell $1", "here", shell) == "No shell here");
  CHECK(calls.empty());
}
