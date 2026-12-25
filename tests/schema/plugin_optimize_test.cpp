#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/plugin_optimize.hpp"
#include "util/session_system_prompt.hpp"

using namespace lazycode::schema::plugin_optimize;

namespace {

const std::vector<std::string> tools = {"shell", "read", "grep", "glob", "edit", "write", "patch"};
const std::string fallback = lazycode::util::session_system_prompt::make({});

ModelMatch model(const char *id, std::optional<std::string> name = std::nullopt,
                 std::optional<std::string> family = std::nullopt) {
  return ModelMatch{id, std::move(name), std::move(family)};
}

std::string rendered(std::string_view prompt) {
  return lazycode::util::session_system_prompt::render(prompt, tools);
}

std::string appended(std::string_view prompt) { return fallback + "\n\n" + rendered(prompt); }

}  // namespace

TEST_CASE("Optimize selects model-lab prompts for every model id", "[plugin-optimize]") {
  struct Case {
    ModelMatch model;
    std::optional<std::string_view> prompt;
    bool append;
  };
  const std::vector<Case> cases = {
      {model("gpt-5"), PROMPT_GPT, false},
      {model("gpt-4.1"), PROMPT_GPT, false},
      {model("o3"), std::nullopt, false},
      {model("gpt-5-codex"), PROMPT_GPT, false},
      {model("gpt-6"), PROMPT_GPT, false},
      {model("gpt-6-astra"), PROMPT_ASTRA, false},
      {model("gpt-5-astra"), PROMPT_ASTRA, false},
      {model("gpt-35-turbo"), PROMPT_GPT, false},
      {model("chatgpt-4o-latest"), PROMPT_GPT, false},
      {model("gpt-6.1-sol"), PROMPT_GPT, false},
      {model("gpt-6-1-sol"), PROMPT_GPT, false},
      {model("openai-gpt-61-sol"), PROMPT_GPT, false},
      {model("gpt-oss-120b"), PROMPT_GPT, false},
      {model("gpt-6.2-sol"), PROMPT_GPT_6_2, false},
      {model("gpt-6-2-sol"), PROMPT_GPT_6_2, false},
      {model("openai-gpt-62-sol"), PROMPT_GPT_6_2, false},
      {model("gpt-6.2-astra"), PROMPT_GPT_6_2, false},
      {model("gpt-6.1-astra"), PROMPT_ASTRA, false},
      {model("gpt-astra-latest"), PROMPT_ASTRA_6_3, false},
      {model("~openai/gpt-astra-latest"), PROMPT_ASTRA_6_3, false},
      {model("gpt-6.3-astra"), PROMPT_ASTRA_6_3, false},
      {model("gpt-6.4-astra"), PROMPT_ASTRA_6_3, false},
      {model("gpt-7-astra"), PROMPT_ASTRA_6_3, false},
      {model("openai/gpt-6-3-astra-fast"), PROMPT_ASTRA_6_3, false},
      {model("gateway-gpt-63-astra"), PROMPT_ASTRA_6_3, false},
      {model("gpt-sol-latest"), PROMPT_GPT_6_2, false},
      {model("gpt-latest"), PROMPT_GPT_6_2, false},
      {model("gpt-6.3-sol"), PROMPT_GPT, false},
      {model("gpt-7"), PROMPT_GPT, false},
      {model("gemini-2.5-pro"), std::nullopt, false},
      {model("claude-sonnet-4"), PROMPT_ANTHROPIC, true},
      {model("kimi-k2"), PROMPT_KIMI, true},
      {model("k3.1-pro", std::nullopt, std::string("kimi-pro")), PROMPT_KIMI, true},
      {model("qwen/qwen3.8-27b-kimiko", std::nullopt, std::string("qwen")), std::nullopt, false},
      {model("orca/orcacyber-k3.1-pro"), std::nullopt, false},
      {model("trinity"), PROMPT_TRINITY, false},
      {model("meta/muse-spark-1.1", std::string("Muse Spark")), PROMPT_META, true},
      {model("llama-3.3"), std::nullopt, false},
  };

  for (const auto &entry : cases) {
    std::string expected;
    if (!entry.prompt) {
      expected = fallback;
    } else if (entry.append) {
      expected = appended(*entry.prompt);
    } else {
      expected = rendered(*entry.prompt);
    }
    CHECK(apply(fallback, entry.model, tools) == expected);
  }
}

TEST_CASE("Optimize inserts the Muse Ember prompt after the opening line", "[plugin-optimize]") {
  const std::vector<std::string> emberIDs = {"muse-ember-1.1", "meta/muse-ember-1.1", "muse-ember-1.0",
                                             "muse-ember-1-1", "muse-ember-1.1-free"};
  const std::vector<std::string> otherIDs = {"muse-spark-1.3", "fireworks/ember-1", "ember-1", "gemini-2.5-pro"};

  const size_t firstNewline = fallback.find('\n');
  REQUIRE(firstNewline != std::string::npos);
  const std::string openingLine = fallback.substr(0, firstNewline);
  size_t tailStart = firstNewline + 1;
  while (tailStart < fallback.size() && fallback[tailStart] == '\n') tailStart++;
  const std::string rest = fallback.substr(tailStart);
  REQUIRE_FALSE(rest.empty());

  std::string trimmedEmber(PROMPT_META_EMBER);
  REQUIRE(trimmedEmber.ends_with('\n'));
  trimmedEmber.pop_back();
  const std::string expectedEmber = openingLine + "\n\n" + trimmedEmber + "\n\n" + rest + "\n\n" + rendered(PROMPT_META);

  for (const auto &id : emberIDs) {
    CHECK(apply(fallback, model(id.c_str()), tools) == expectedEmber);
    CHECK(applyRules(fallback, model(id.c_str()), tools, metaPluginRules()) == expectedEmber);
  }

  const std::string singleLine = "You are an AI agent.";
  const std::string expectedSingle =
      singleLine + "\n\n" + std::string(PROMPT_META_EMBER) + "\n\n" + rendered(PROMPT_META);
  CHECK(apply(singleLine, model("muse-ember-1.1"), tools) == expectedSingle);

  for (const auto &id : otherIDs) {
    const bool muse = id.find("muse") != std::string::npos;
    CHECK(apply(fallback, model(id.c_str()), tools) == (muse ? appended(PROMPT_META) : fallback));
  }
}

TEST_CASE("Optimize matches Kimi by family before falling back to id and name", "[plugin-optimize]") {
  struct Case {
    ModelMatch model;
    bool kimi;
  };
  const std::vector<Case> cases = {
      {model("k3.1-pro", std::nullopt, std::string("kimi-pro")), true},
      {model("nw-large", std::nullopt, std::string("kimi-pro")), true},
      {model("kimi-latest"), true},
      {model("kimi-k2"), true},
      {model("custom-deployment", std::string("Kimi Latest")), true},
      {model("custom-deployment", std::nullopt, std::string("")), false},
      {model("custom-deployment", std::string("Kimi Latest"), std::string("")), true},
      {model("qwen/qwen3.8-27b-kimiko", std::nullopt, std::string("qwen")), false},
      {model("orca/orcacyber-k3.1-pro"), false},
      {model("krea/k3-edit"), false},
      {model("gpt-5", std::nullopt, std::string("gpt")), false},
      {model("kimi-latest", std::nullopt, std::string("")), true},
  };

  for (const auto &entry : cases) {
    const std::string expected = entry.kimi ? appended(PROMPT_KIMI) : fallback;
    CHECK(applyRules(fallback, entry.model, tools, kimiPluginRules()) == expected);
  }
}

TEST_CASE("Optimize selects prompts by catalog id rather than aliased api model ids", "[plugin-optimize]") {
  struct Case {
    ModelMatch model;
    std::optional<std::string_view> prompt;
    bool append;
  };
  const std::vector<Case> cases = {
      {model("gpt-5-alias"), PROMPT_GPT, false},
      {model("gpt-6-alias"), PROMPT_GPT, false},
      {model("gpt-5-astra-alias"), PROMPT_ASTRA, false},
      {model("openai-alias"), std::nullopt, false},
      {model("codex-family-alias", std::nullopt, std::string("GPT-CODEX")), std::nullopt, false},
      {model("astra-api-alias"), std::nullopt, false},
      {model("astra-family-alias", std::nullopt, std::string("gpt-6")), std::nullopt, false},
      {model("claude-catalog-alias"), PROMPT_ANTHROPIC, true},
      {model("anthropic-api-alias"), std::nullopt, false},
      {model("anthropic-family-alias", std::nullopt, std::string("CLAUDE-SONNET")), std::nullopt, false},
  };

  const std::vector<std::string> before = tools;
  for (const auto &entry : cases) {
    std::string expected = fallback;
    if (entry.prompt) expected = entry.append ? appended(*entry.prompt) : rendered(*entry.prompt);
    CHECK(apply(fallback, entry.model, tools) == expected);
  }
  CHECK(tools == before);
}

TEST_CASE("Optimize combines prompts with override, append and after-first-line modes", "[plugin-optimize]") {
  CHECK(combine("base", "rendered", Mode::overridePrompt) == "rendered");
  CHECK(combine("base", "rendered\n", Mode::append) == "base\n\nrendered\n");
  CHECK(combine("head\n\n\nbody", "inserted\n", Mode::afterFirstLine) == "head\n\ninserted\n\nbody");
  CHECK(combine("head\n\n\n", "inserted\n", Mode::afterFirstLine) == "head\n\ninserted\n");
  CHECK(combine("head", "inserted\n", Mode::afterFirstLine) == "head\n\ninserted\n");
  CHECK(combine("head\n\nbody", "\xE3\x80\x80", Mode::afterFirstLine) == "head\n\n\n\nbody");
  CHECK(combine("head\n\nbody", "  \tinserted\xC2\xA0\n", Mode::afterFirstLine) == "head\n\n  \tinserted\n\nbody");
}

TEST_CASE("Optimize applies individual plugin rules and preserves rule registration order", "[plugin-optimize]") {
  CHECK(applyRules(fallback, model("gpt-5"), tools, openAIPluginRules()) == rendered(PROMPT_GPT));
  CHECK(applyRules(fallback, model("claude-sonnet-4"), tools, anthropicPluginRules()) == appended(PROMPT_ANTHROPIC));
  CHECK(applyRules(fallback, model("gemini-2.5-pro"), tools, arceePluginRules()) == fallback);
  CHECK(applyRules(fallback, model("trinity"), tools, arceePluginRules()) == rendered(PROMPT_TRINITY));
  CHECK(applyRules(fallback, model("meta/muse-spark-1.1"), tools, metaPluginRules()) == appended(PROMPT_META));
  CHECK(applyRules(fallback, model("kimi-k2"), tools, kimiPluginRules()) == appended(PROMPT_KIMI));
  CHECK(applyRules(fallback, model("gpt-5"), tools, arceePluginRules()) == fallback);

  const std::string combined =
      rendered(PROMPT_TRINITY) + "\n\n" + rendered(PROMPT_META) + "\n\n" + rendered(PROMPT_KIMI);
  CHECK(apply(fallback, model("gpt-5-claude-trinity-muse-kimi"), tools) == combined);
  CHECK(allRules().size() == 6);
}

TEST_CASE("Optimize embeds prompt assets verbatim and handles OpenAI Astra boundary matching", "[plugin-optimize]") {
  CHECK(PROMPT_GPT.size() == 2909);
  CHECK(PROMPT_GPT_6_2.size() == 8112);
  CHECK(PROMPT_ASTRA.size() == 4162);
  CHECK(PROMPT_ASTRA_6_3.size() == 5870);
  CHECK(PROMPT_META.size() == 4316);
  CHECK(PROMPT_META_EMBER.size() == 845);
  CHECK(PROMPT_KIMI.size() == 226);
  CHECK(PROMPT_TRINITY.size() == 7961);
  CHECK(PROMPT_ANTHROPIC.size() == 300);
  for (const std::string_view &prompt : {PROMPT_GPT, PROMPT_GPT_6_2, PROMPT_ASTRA, PROMPT_ASTRA_6_3, PROMPT_META,
                                         PROMPT_META_EMBER, PROMPT_KIMI, PROMPT_TRINITY, PROMPT_ANTHROPIC}) {
    CHECK(prompt.ends_with('\n'));
  }

  CHECK(optimizeOpenAI(model("gpt-6-astra-fast")) == PROMPT_ASTRA);
  CHECK(optimizeOpenAI(model("gpt-6.3-astrax")) == PROMPT_ASTRA);
  CHECK(optimizeOpenAI(model("gpt-6.3-astra_fast")) == PROMPT_ASTRA);
  CHECK(optimizeOpenAI(model("GPT-6.3-ASTRA")) == PROMPT_ASTRA_6_3);
  CHECK(optimizeOpenAI(model("gpt-gpt-6.3-astra")) == PROMPT_ASTRA_6_3);
  CHECK(optimizeOpenAI(model("gpt-6.03-astra")) == PROMPT_ASTRA_6_3);
  CHECK(optimizeOpenAI(model("gpt-6.2-astra")) == PROMPT_GPT_6_2);
  CHECK_FALSE(optimizeOpenAI(model("o3")));
  CHECK_FALSE(optimizeAnthropic(model("gpt-5")));
  CHECK_FALSE(optimizeArcee(model("gemini-2.5-pro")));
  CHECK_FALSE(optimizeKimi(model("qwen/qwen3.8-27b-kimiko", std::nullopt, std::string("qwen"))));
}
