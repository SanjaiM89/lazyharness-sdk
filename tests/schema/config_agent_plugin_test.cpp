#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/config_agent_plugin.hpp"
#include "schema/permission_policy.hpp"
#include "schema/v1/config_agent.hpp"
#include "schema/v1/config_migrate.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_agent_plugin;
using lazycode::schema::permission::Effect;
using lazycode::schema::permission::Rule;

namespace {

namespace pp = lazycode::schema::permission_policy;
namespace cav1 = lazycode::schema::config_agent_v1;
namespace cmg = lazycode::schema::config_migrate_v1;

SourceFile source(const std::string &filepath, bool primary = false) {
  return SourceFile{"/config", filepath, primary};
}

std::optional<config::Document> decodeMarkdown(const std::string &frontmatter, const std::string &body,
                                               SourceFile file) {
  const std::string content = "---\n" + frontmatter + "\n---\n" + body;
  return decode(file, content);
}

config::agent::Info singleAgent(const config::Document &document, const std::string &id) {
  REQUIRE(document.info.agents.has_value());
  const auto found = document.info.agents->find(id);
  REQUIRE(found != document.info.agents->end());
  return found->second;
}

std::optional<std::map<std::string, std::string>> stringMap(
    std::initializer_list<std::pair<const std::string, std::string>> items) {
  return std::map<std::string, std::string>(items);
}

}  // namespace

TEST_CASE("ignores named agent color tokens", "[config-agent-plugin]") {
  const auto decoded = decode<config::Info>(Json{
      {"agents", {{"reviewer", {{"description", "Reviews"}, {"color", "warning"}}}}},
  });
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().agents.has_value());
  const config::agent::Info &reviewer = decoded.value().agents->at("reviewer");
  CHECK(reviewer.description == std::optional<std::string>("Reviews"));
  CHECK_FALSE(reviewer.color.has_value());
}

TEST_CASE("keeps schema fields and name out of legacy agent options", "[config-agent-plugin]") {
  const cav1::Info agent = cav1::decode(Json::parse(R"({
    "name": "reviewer",
    "model": "test/model",
    "variant": "high",
    "temperature": 0.5,
    "top_p": 0.9,
    "prompt": "Review carefully.",
    "tools": {"edit": false},
    "disable": false,
    "description": "Reviews changes",
    "mode": "subagent",
    "hidden": true,
    "options": {"existing": true},
    "color": "#112233",
    "steps": 10,
    "maxSteps": 20,
    "permission": {"read": "allow"},
    "custom": "preserved"
  })"));
  REQUIRE(agent.options.has_value());
  REQUIRE(agent.options->size() == 2);
  CHECK(agent.options->at("existing") == Json(true));
  CHECK(agent.options->at("custom") == Json("preserved"));
  for (const char *field : {"name", "model", "variant", "temperature", "top_p", "prompt", "tools", "disable",
                            "description", "mode", "hidden", "color", "steps", "maxSteps", "permission"}) {
    CHECK_FALSE(agent.options->contains(field));
  }
}

TEST_CASE("keeps Markdown legacy permission precedence in source order", "[config-agent-plugin]") {
  const auto document =
      decodeMarkdown("permission:\n  \"*\": allow\n  bash: ask\n  edit: deny", "Review carefully.",
                     source("/config/agents/reviewer.md"));
  REQUIRE(document.has_value());
  const config::agent::Info &agent = singleAgent(*document, "reviewer");
  REQUIRE(agent.permissions.has_value());
  const pp::Policy policy = pp::fromRules({*agent.permissions});
  CHECK(pp::evaluate(policy, "shell", "ls").effect == Effect::ask);
  CHECK(pp::evaluate(policy, "edit", "example.txt").effect == Effect::deny);
  CHECK(pp::evaluate(policy, "webfetch", "*").effect == Effect::allow);
}

TEST_CASE("loads Markdown agents with flow collections alongside unquoted-colon descriptions",
          "[config-agent-plugin]") {
  const auto document = decodeMarkdown(
      "description: Review changes. Keywords: review, audit\n"
      "model: { providerID: example, model: chat, variant: high }\n"
      "permissions: [{ action: edit, resource: \"*\", effect: deny }]",
      "Review carefully.", source("/config/agents/reviewer.md"));
  REQUIRE(document.has_value());
  const config::agent::Info &agent = singleAgent(*document, "reviewer");
  CHECK(agent.description == std::optional<std::string>("Review changes. Keywords: review, audit"));
  CHECK(agent.model == std::optional<config::model::Selection>(
                           config::model::Selection{"example", "chat", "high"}));
  REQUIRE(agent.permissions.has_value());
  CHECK(*agent.permissions ==
        permission::Ruleset{{"edit", "*", Effect::deny}});
  const pp::Policy policy = pp::fromRules({*agent.permissions});
  CHECK(pp::evaluate(policy, "edit", "example.txt").effect == Effect::deny);
}

TEST_CASE("loads Markdown legacy temperature without a separate variant", "[config-agent-plugin]") {
  const auto document = decodeMarkdown("model: example/chat\ntemperature: 0.5", "Review carefully.",
                                       source("/config/agents/reviewer.md"));
  REQUIRE(document.has_value());
  const config::agent::Info &agent = singleAgent(*document, "reviewer");
  CHECK(agent.model ==
        std::optional<config::model::Selection>(config::model::Selection{"example", "chat", std::nullopt}));
  REQUIRE(agent.request.has_value());
  REQUIRE(agent.request->body.has_value());
  REQUIRE(agent.request->body->contains("temperature"));
  CHECK(agent.request->body->at("temperature") == Json(0.5));
}

TEST_CASE("loads Markdown legacy temperature with a separate variant", "[config-agent-plugin]") {
  const auto document = decodeMarkdown("model: example/chat\ntemperature: 0.5\nvariant: high",
                                       "Review carefully.", source("/config/agents/reviewer.md"));
  REQUIRE(document.has_value());
  const config::agent::Info &agent = singleAgent(*document, "reviewer");
  CHECK(agent.model == std::optional<config::model::Selection>(
                           config::model::Selection{"example", "chat", "high"}));
  REQUIRE(agent.request.has_value());
  REQUIRE(agent.request->body.has_value());
  CHECK(agent.request->body->at("temperature") == Json(0.5));
}

TEST_CASE("loads Markdown model references from separate and structured variants", "[config-agent-plugin]") {
  struct Case {
    std::string frontmatter;
    std::optional<config::model::Selection> model;
  };
  const std::vector<Case> cases = {
      {"model: example/chat\nvariant: high", config::model::Selection{"example", "chat", "high"}},
      {"model: example/chat", config::model::Selection{"example", "chat", std::nullopt}},
      {"model: example/chat#high", config::model::Selection{"example", "chat", "high"}},
      {"model:\n  providerID: example\n  model: chat\n  variant: high",
       config::model::Selection{"example", "chat", "high"}},
      {"model:\n  providerID: example\n  model: chat", config::model::Selection{"example", "chat", std::nullopt}},
      {"variant: high", std::nullopt},
      {"model: example/chat#high\nvariant: low", config::model::Selection{"example", "chat", "high"}},
      {"model:\n  providerID: example\n  model: chat\n  variant: high\nvariant: low",
       config::model::Selection{"example", "chat", "high"}},
  };
  for (const auto &item : cases) {
    for (const bool native : {false, true}) {
      const std::string extra =
          native ? "\nrequest:\n  headers:\n    x-agent: native\n  body:\n    effort: high\n"
                   "permissions:\n  - action: edit\n    resource: \"*\"\n    effect: deny"
                 : "";
      const auto document =
          decodeMarkdown(item.frontmatter + extra, "Review carefully.", source("/config/agents/reviewer.md"));
      REQUIRE(document.has_value());
      const config::agent::Info &agent = singleAgent(*document, "reviewer");
      CHECK(agent.model == item.model);
      REQUIRE(agent.request.has_value() == native);
      if (native) {
        CHECK(agent.request->headers == stringMap({{"x-agent", "native"}}));
        REQUIRE(agent.request->body.has_value());
        CHECK(agent.request->body->at("effort") == Json("high"));
        REQUIRE(agent.permissions.has_value());
        CHECK(*agent.permissions == permission::Ruleset{{"edit", "*", Effect::deny}});
      }
    }
  }
}

TEST_CASE("matches POSIX paths against home-relative permissions", "[config-agent-plugin]") {
  const permission::Ruleset rules = {
      {"external_directory", "~/p/**", Effect::allow},
      {"external_directory", "/some/~/path", Effect::deny},
      {"external_directory", "$HOMELESS/**", Effect::deny},
      {"shell", "$HOME/private/**", Effect::deny},
      {"external_directory", "$HOME/cache/**", Effect::deny},
  };
  const permission::Ruleset permissions = expandPermissions(rules, "/home/test");
  CHECK(permissions[0].resource == "/home/test/p/**");
  CHECK(permissions[1].resource == "/some/~/path");
  CHECK(permissions[2].resource == "$HOMELESS/**");
  CHECK(permissions[3].resource == "$HOME/private/**");
  CHECK(permissions[4].resource == "/home/test/cache/**");

  const pp::Policy policy = pp::fromRules({permissions});
  CHECK(pp::evaluate(policy, "external_directory", "/home/test/p/opencode/src/*").effect == Effect::allow);
  CHECK(pp::evaluate(policy, "external_directory", "/home/test/cache/files/*").effect == Effect::deny);
  CHECK(pp::evaluate(policy, "external_directory", "/some/~/path").effect == Effect::deny);
  CHECK(pp::evaluate(policy, "external_directory", "$HOMELESS/private/*").effect == Effect::deny);
  CHECK(pp::evaluate(policy, "shell", "$HOME/private/key").effect == Effect::deny);
  CHECK_FALSE(std::any_of(permissions.begin(), permissions.end(), [](const Rule &rule) {
    return rule.action == "shell" && rule.resource == "/home/test/private/**";
  }));
}

TEST_CASE("matches Windows paths against home-relative permissions", "[config-agent-plugin]") {
  const permission::Ruleset rules = {
      {"external_directory", "~/p/**", Effect::allow},
      {"external_directory", "$HOME/cache/**", Effect::deny},
      {"read", "$HOME\\secret\\**", Effect::deny},
      {"shell", "~/raw", Effect::ask},
  };
  const permission::Ruleset permissions = expandPermissions(rules, "C:\\Users\\test");
  CHECK(permissions[0].resource == "C:\\Users\\test\\p\\**");
  CHECK(permissions[1].resource == "C:\\Users\\test\\cache\\**");
  CHECK(permissions[2].resource == "C:\\Users\\test\\secret\\**");
  CHECK(permissions[3].resource == "~/raw");

  const pp::Policy policy = pp::fromRules({permissions});
  CHECK(pp::evaluate(policy, "external_directory", "C:\\Users\\test\\p\\opencode\\src\\*").effect == Effect::allow);
  CHECK(pp::evaluate(policy, "external_directory", "C:\\Users\\test\\cache\\files\\*").effect == Effect::deny);
}

TEST_CASE("expandHome handles standalone, trailing and non-home resources", "[config-agent-plugin]") {
  CHECK(isPathAction("external_directory"));
  CHECK(isPathAction("read"));
  CHECK(isPathAction("edit"));
  CHECK_FALSE(isPathAction("shell"));
  CHECK_FALSE(isPathAction("*"));

  CHECK(expandHome("~", "/home/test") == "/home/test");
  CHECK(expandHome("$HOME", "/home/test") == "/home/test");
  CHECK(expandHome("~/", "/home/test") == "/home/test");
  CHECK(expandHome("$HOME/", "/home/test") == "/home/test");
  CHECK(expandHome("$HOME\\", "C:\\Users\\test") == "C:\\Users\\test");
  CHECK(expandHome("~/../cache/*", "/home/test") == "/home/cache/*");
  CHECK(expandHome("~other", "/home/test") == "~other");
  CHECK(expandHome("$HOMELESS/**", "/home/test") == "$HOMELESS/**");
  CHECK(expandHome("/absolute", "/home/test") == "/absolute");
}

TEST_CASE("loads legacy file-based agents from config directories", "[config-agent-plugin]") {
  const auto reviewer = decodeMarkdown(
      "model: openrouter/openai/gpt-5\n"
      "description: Markdown description\n"
      "temperature: 0.5\n"
      "tools:\n"
      "  write: false",
      "Review carefully.", source("/config/agents/reviewer.md"));
  REQUIRE(reviewer.has_value());
  CHECK(reviewer->path == std::optional<std::string>("/config/agents/reviewer.md"));
  const config::agent::Info &reviewerAgent = singleAgent(*reviewer, "reviewer");
  CHECK(reviewerAgent.model == std::optional<config::model::Selection>(
                                   config::model::Selection{"openrouter", "openai/gpt-5", std::nullopt}));
  CHECK(reviewerAgent.system == std::optional<std::string>("Review carefully."));
  CHECK(reviewerAgent.description == std::optional<std::string>("Markdown description"));
  REQUIRE(reviewerAgent.request.has_value());
  REQUIRE(reviewerAgent.request->body.has_value());
  CHECK(reviewerAgent.request->body->at("temperature") == Json(0.5));
  CHECK(reviewerAgent.permissions ==
        std::optional<permission::Ruleset>(permission::Ruleset{{"edit", "*", Effect::deny}}));

  const auto helper = decode(source("/config/agents/team/helper.md"), "Help the team.");
  REQUIRE(helper.has_value());
  CHECK(singleAgent(*helper, "team/helper").system == std::optional<std::string>("Help the team."));

  const auto native = decodeMarkdown(
      "variant: high\n"
      "request:\n"
      "  headers:\n"
      "    x-agent: native\n"
      "  body:\n"
      "    effort: high\n"
      "permissions:\n"
      "  - action: edit\n"
      "    resource: \"*\"\n"
      "    effect: deny",
      "Use native v2 fields.", source("/config/agents/native.md"));
  REQUIRE(native.has_value());
  const config::agent::Info &nativeAgent = singleAgent(*native, "native");
  CHECK(nativeAgent.system == std::optional<std::string>("Use native v2 fields."));
  REQUIRE(nativeAgent.request.has_value());
  CHECK(nativeAgent.request->headers == stringMap({{"x-agent", "native"}}));
  REQUIRE(nativeAgent.request->body.has_value());
  CHECK(nativeAgent.request->body->at("effort") == Json("high"));
  CHECK(nativeAgent.permissions ==
        std::optional<permission::Ruleset>(permission::Ruleset{{"edit", "*", Effect::deny}}));

  const auto themed = decodeMarkdown("description: Themed\nmode: subagent\ncolor: accent", "Use a theme color.",
                                     source("/config/agents/themed.md"));
  REQUIRE(themed.has_value());
  const config::agent::Info &themedAgent = singleAgent(*themed, "themed");
  CHECK(themedAgent.system == std::optional<std::string>("Use a theme color."));
  CHECK(themedAgent.description == std::optional<std::string>("Themed"));
  CHECK(themedAgent.mode == std::optional<agent::Mode>(agent::Mode::subagent));
  CHECK_FALSE(themedAgent.color.has_value());

  const auto disabled = decodeMarkdown("disabled: true", "Disabled", source("/config/agents/disabled.md"));
  REQUIRE(disabled.has_value());
  CHECK(singleAgent(*disabled, "disabled").disabled == std::optional<bool>(true));

  CHECK_FALSE(decode(source("/config/agents/empty.md"), "").has_value());

  const auto plan = decode(source("/config/modes/plan.md", true), "Make a plan.");
  REQUIRE(plan.has_value());
  const config::agent::Info &planAgent = singleAgent(*plan, "plan");
  CHECK(planAgent.system == std::optional<std::string>("Make a plan."));
  CHECK(planAgent.mode == std::optional<agent::Mode>(agent::Mode::primary));
}

TEST_CASE("reads agent files that use V2 fields as V2", "[config-agent-plugin]") {
  const auto named = decodeMarkdown(
      "name: named\n"
      "description: Named reviewer\n"
      "permissions:\n"
      "  - action: edit\n"
      "    resource: \"*\"\n"
      "    effect: deny",
      "Review only.", source("/config/agents/reviewer.md"));
  REQUIRE(named.has_value());
  const config::agent::Info &namedAgent = singleAgent(*named, "named");
  CHECK(namedAgent.description == std::optional<std::string>("Named reviewer"));
  CHECK(namedAgent.system == std::optional<std::string>("Review only."));
  CHECK(namedAgent.permissions ==
        std::optional<permission::Ruleset>(permission::Ruleset{{"edit", "*", Effect::deny}}));
  CHECK_FALSE(namedAgent.request.has_value());

  const auto mixed = decodeMarkdown(
      "tools:\n"
      "  shell: false\n"
      "permissions:\n"
      "  - action: edit\n"
      "    resource: \"*\"\n"
      "    effect: deny",
      "Mixed fields.", source("/config/agents/mixed.md"));
  REQUIRE(mixed.has_value());
  const config::agent::Info &mixedAgent = singleAgent(*mixed, "mixed");
  CHECK_FALSE(mixedAgent.request.has_value());
  CHECK(mixedAgent.permissions ==
        std::optional<permission::Ruleset>(permission::Ruleset{{"edit", "*", Effect::deny}}));
}

TEST_CASE("renames legacy media tool permissions in markdown agents", "[config-agent-plugin]") {
  const auto document = decodeMarkdown(
      "permissions:\n"
      "  - action: experimental_image_generate\n"
      "    resource: \"*\"\n"
      "    effect: allow\n"
      "  - action: experimental_video_generate\n"
      "    resource: \"*\"\n"
      "    effect: deny",
      "Generate.", source("/config/agents/media.md"));
  REQUIRE(document.has_value());
  const config::agent::Info &agent = singleAgent(*document, "media");
  REQUIRE(agent.permissions.has_value());
  CHECK(*agent.permissions ==
        permission::Ruleset{{"generate_image", "*", Effect::allow}, {"generate_video", "*", Effect::deny}});
}

TEST_CASE("markdown agent files with invalid content yield no document", "[config-agent-plugin]") {
  CHECK_FALSE(decode(source("/config/agents/bad.md"), "---\ndescription: [unclosed\n---\nBody").has_value());
  CHECK_FALSE(decode(source("/config/agents/bad.md"), "---\nsteps: -1\n---\nInvalid").has_value());
  CHECK_FALSE(
      decode(source("/config/agents/bad.md"), "---\npermission:\n  read: invalid\n---\nInvalid").has_value());
}

TEST_CASE("discovers legacy agent markdown sources in pattern order with sorted files", "[config-agent-plugin]") {
  std::vector<std::string> calls;
  const Scan scan = [&](const std::string &directory, const std::string &pattern) {
    calls.push_back(directory + ":" + pattern);
    if (pattern == legacySources[0].pattern) {
      return std::vector<std::string>{directory + "/agents/z.md", directory + "/agent/a.md"};
    }
    if (pattern == legacySources[1].pattern) {
      return std::vector<std::string>{directory + "/modes/plan.md"};
    }
    return std::vector<std::string>{};
  };
  const std::vector<SourceFile> files = discover("/config", scan);
  CHECK(calls == std::vector<std::string>{"/config:{agent,agents}/**/*.md", "/config:{mode,modes}/*.md"});
  CHECK(files == std::vector<SourceFile>{
                     SourceFile{"/config", "/config/agent/a.md", false},
                     SourceFile{"/config", "/config/agents/z.md", false},
                     SourceFile{"/config", "/config/modes/plan.md", true},
                 });
}

TEST_CASE("discover returns no files when a source scan fails", "[config-agent-plugin]") {
  const Scan scan = [](const std::string &directory, const std::string &pattern) {
    if (pattern == legacySources[1].pattern) throw std::runtime_error("scan failed");
    return std::vector<std::string>{directory + "/agents/a.md"};
  };
  CHECK(discover("/config", scan).empty());
}
