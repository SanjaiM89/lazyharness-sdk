#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ai/provider_package_metadata.hpp"
#include "ai/variant.hpp"
#include "schema/codec.hpp"
#include "schema/config/provider.hpp"
#include "schema/model.hpp"

using lazycode::ai::variant::Support;
using lazycode::schema::Json;
namespace mdl = lazycode::schema::model;
namespace cfg_provider = lazycode::schema::config::provider;

namespace {

mdl::Info model(const std::string &packageName, const std::string &modelID,
                std::optional<int64_t> output = std::nullopt, const std::string &providerID = "test") {
  auto result = mdl::defaultInfo(providerID, modelID);
  result.package = packageName;
  result.modelID = modelID;
  if (output) result.limit.output = *output;
  return result;
}

Json resolveJson(const mdl::Info &input, const std::vector<Support> &supports) {
  Json out = Json::array();
  for (const auto &item : lazycode::ai::variant::resolve(input, supports)) {
    out.push_back(lazycode::schema::encodeValue<mdl::Variant>(item));
  }
  return out;
}

Support effortSupport() {
  Support out;
  out.type = Support::Type::effort;
  return out;
}

Support effortSupport(std::vector<std::string> values) {
  Support out;
  out.type = Support::Type::effort;
  out.values = std::move(values);
  return out;
}

Support toggleSupport() {
  Support out;
  out.type = Support::Type::toggle;
  return out;
}

Support budgetSupport(std::optional<int64_t> minimum = std::nullopt,
                      std::optional<int64_t> maximum = std::nullopt) {
  Support out;
  out.type = Support::Type::budget_tokens;
  out.min = minimum;
  out.max = maximum;
  return out;
}

cfg_provider::Reasoning reasoning(const Json &value) {
  return lazycode::schema::decodeValue<cfg_provider::Reasoning>(value);
}

Json withId(Json value, const std::string &id) {
  value["id"] = id;
  return value;
}

}  // namespace

TEST_CASE("spells Messages variants for each provider", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/anthropic", "claude-opus-4-5"),
                    {effortSupport({"low", "high"}), budgetSupport(1024)}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"},
                                   {"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"effort", "high"},
                                   {"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/anthropic", "claude-opus-4-8"),
                    {effortSupport({"low", "max"})}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"effort", "max"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/minimax/messages", "MiniMax-M3"), {toggleSupport()}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "thinking"}, {"settings", Json{{"thinking", Json{{"type", "adaptive"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/moonshot/messages", "k3"),
                    {toggleSupport(), effortSupport({"low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "low"}, {"settings", Json{{"effort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"effort", "high"}}}},
            Json{{"id", "max"}, {"settings", Json{{"effort", "max"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/messages", "qwen3.8-max"),
                    {toggleSupport(), effortSupport({"low", "medium", "xhigh"}),
                     budgetSupport(1024, 262144)}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"}, {"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "medium"},
                 {"settings", Json{{"effort", "medium"}, {"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "xhigh"},
                 {"settings", Json{{"effort", "xhigh"}, {"thinking", Json{{"type", "enabled"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/zai-coding-plan/messages", "glm-5.3"),
                    {toggleSupport(), effortSupport({"low", "high", "max"}), budgetSupport(1024)}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"}, {"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"effort", "high"}, {"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"effort", "max"}, {"thinking", Json{{"type", "enabled"}}}}}},
        }));
}

TEST_CASE("recognizes Claude version spellings and future models", "[variant]") {
  for (const auto &id : {"claude-sonnet-3.7", "claude-sonnet-3-7", "claude-3.7-sonnet",
                         "claude-3-7-sonnet"}) {
    CHECK(resolveJson(model("@opencode/ai/providers/anthropic", id), {effortSupport()}) ==
          Json::array({
              Json{{"id", "high"},
                   {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
              Json{{"id", "max"},
                   {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 31999}}}}}},
          }));
  }

  const Json future = Json::array({
      Json{{"id", "low"},
           {"settings", Json{{"effort", "low"},
                             {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
      Json{{"id", "medium"},
           {"settings", Json{{"effort", "medium"},
                             {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
      Json{{"id", "high"},
           {"settings", Json{{"effort", "high"},
                             {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
      Json{{"id", "xhigh"},
           {"settings", Json{{"effort", "xhigh"},
                             {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
      Json{{"id", "max"},
           {"settings", Json{{"effort", "max"},
                             {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
  });
  CHECK(resolveJson(model("@opencode/ai/providers/anthropic", "claude-opus-6"), {effortSupport()}) ==
        future);

  CHECK(resolveJson(model("@opencode/ai/providers/anthropic", "claude-haiku-4-5", 64000),
                    {budgetSupport(1024, 64000)}) ==
        Json::array({
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 31999}}}}}},
        }));
}

TEST_CASE("spells SAP AI Core effort and budget variants for %s", "[variant]") {
  for (const auto &packageName : {"@jerome-benoit/sap-ai-provider-v2", "@jerome-benoit/sap-ai-provider"}) {
    const std::string pkg = std::string("aisdk:") + packageName;
    CHECK(resolveJson(model(pkg, "gpt-5"), {effortSupport({"low", "high"})}) ==
          Json::array({
              Json{{"id", "low"}, {"settings", Json{{"modelParams", Json{{"reasoning_effort", "low"}}}}}},
              Json{{"id", "high"},
                   {"settings", Json{{"modelParams", Json{{"reasoning_effort", "high"}}}}}},
          }));
    CHECK(resolveJson(model(pkg, "gemini-2.5-flash", 20000), {budgetSupport(0, 16000)}) ==
          Json::array({
              Json{{"id", "high"},
                   {"settings", Json{{"modelParams",
                                      Json{{"thinkingConfig",
                                            Json{{"includeThoughts", true}, {"thinkingBudget", 8000}}}}}}}},
              Json{{"id", "max"},
                   {"settings", Json{{"modelParams",
                                      Json{{"thinkingConfig",
                                            Json{{"includeThoughts", true}, {"thinkingBudget", 16000}}}}}}}},
          }));
  }
}

TEST_CASE("spells Cloudflare AI Gateway variants for their upstream routes", "[variant]") {
  const std::string pkg = "@opencode/ai/providers/cloudflare-ai-gateway";
  const auto responses = [](const std::string &effort) {
    return Json{{"id", effort},
                {"settings", Json{{"reasoningEffort", effort},
                                  {"reasoningSummary", "auto"},
                                  {"include", Json::array({"reasoning.encrypted_content"})}}}};
  };
  CHECK(resolveJson(model(pkg, "openai/gpt-5.4"), {effortSupport({"low", "xhigh"})}) ==
        Json::array({responses("low"), responses("xhigh")}));
  CHECK(resolveJson(model(pkg, "anthropic/claude-sonnet-4-6"), {effortSupport({"low", "high"})}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"effort", "high"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
        }));
  CHECK(resolveJson(model(pkg, "xai/grok-4.6"), {effortSupport({"low", "high"})}) ==
        Json::array({
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
        }));
}

TEST_CASE("spells Vercel AI Gateway variants for their selected routes", "[variant]") {
  const std::string pkg = "@opencode/ai/providers/vercel-ai-gateway";
  const auto responses = [](const std::string &effort) {
    return Json{{"id", effort},
                {"settings", Json{{"reasoningEffort", effort},
                                  {"reasoningSummary", "auto"},
                                  {"include", Json::array({"reasoning.encrypted_content"})}}}};
  };
  CHECK(resolveJson(model(pkg, "openai/gpt-5.4"), {effortSupport({"low", "xhigh"})}) ==
        Json::array({responses("low"), responses("xhigh")}));

  const Json grokIds = resolveJson(model(pkg, "spacexai/grok-4.7"), {effortSupport()});
  REQUIRE(grokIds.size() == 3);
  CHECK(grokIds[0]["id"] == "low");
  CHECK(grokIds[1]["id"] == "medium");
  CHECK(grokIds[2]["id"] == "high");

  CHECK(resolveJson(model(pkg, "anthropic/claude-sonnet-4.6"),
                    {effortSupport({"none", "low", "high"})}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"effort", "high"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
        }));

  CHECK(resolveJson(model(pkg, "meta/muse-spark-1.3"), {effortSupport({"low", "high"})}) ==
        Json::array({
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
        }));

  CHECK(resolveJson(model(pkg, "alibaba/qwen-3-32b", 38912),
                    {toggleSupport(), budgetSupport(1, 38912)}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 19456}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 38911}}}}}},
        }));

  CHECK(resolveJson(model(pkg + "/chat", "anthropic/claude-sonnet-4.6"), {effortSupport({"high"})}) ==
        Json::array({Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}}}));

  CHECK(resolveJson(model(pkg + "/messages", "anthropic/claude-sonnet-4.6"),
                    {effortSupport({"high"})}) ==
        Json::array({
            Json{{"id", "high"},
                 {"settings", Json{{"effort", "high"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
        }));

  const Json responseIds = resolveJson(model(pkg + "/responses", "spacexai/grok-4.7"), {effortSupport()});
  REQUIRE(responseIds.size() == 3);
  CHECK(responseIds[0]["id"] == "low");
  CHECK(responseIds[1]["id"] == "medium");
  CHECK(responseIds[2]["id"] == "high");
}

TEST_CASE("spells xAI Responses variants with catalog effort levels", "[variant]") {
  const std::vector<Support> supports = {effortSupport({"low", "medium", "high", "xhigh"})};
  Json expected = Json::array();
  for (const auto &effort : {"low", "medium", "high", "xhigh"}) {
    expected.push_back(Json{
        {"id", effort},
        {"settings", Json{{"reasoningEffort", effort},
                          {"reasoningSummary", "auto"},
                          {"include", Json::array({"reasoning.encrypted_content"})}}},
    });
  }
  CHECK(resolveJson(model("@opencode/ai/providers/xai", "grok-4.6"), supports) == expected);

  CHECK(resolveJson(model("@opencode/ai/providers/xai", "grok-4.3"),
                    {effortSupport({"none", "low"})}) ==
        Json::array({
            Json{{"id", "none"},
                 {"settings", Json{{"reasoningEffort", "none"},
                                   {"reasoningSummary", "auto"},
                                   {"include", Json::array({"reasoning.encrypted_content"})}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"reasoningEffort", "low"},
                                   {"reasoningSummary", "auto"},
                                   {"include", Json::array({"reasoning.encrypted_content"})}}}},
        }));

  const Json ids = resolveJson(model("@opencode/ai/providers/xai", "grok-4.6"), {effortSupport()});
  REQUIRE(ids.size() == 3);
  CHECK(ids[0]["id"] == "low");
  CHECK(ids[1]["id"] == "medium");
  CHECK(ids[2]["id"] == "high");
}

TEST_CASE("spells Chat Completions variants for direct providers", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/deepseek", "deepseek-v4-flash"),
                    {toggleSupport(), effortSupport({"low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"body", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"reasoningEffort", "low"}}},
                 {"body", Json{{"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"reasoningEffort", "high"}}},
                 {"body", Json{{"thinking", Json{{"type", "enabled"}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"reasoningEffort", "max"}}},
                 {"body", Json{{"thinking", Json{{"type", "enabled"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/moonshot/chat", "kimi-k3"),
                    {toggleSupport(), effortSupport({"low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
            Json{{"id", "max"}, {"settings", Json{{"reasoningEffort", "max"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/moonshot/chat", "kimi-k2.6"), {toggleSupport()}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "thinking"}, {"settings", Json{{"thinking", Json{{"type", "enabled"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/chat", "qwen3.8-max"),
                    {toggleSupport(), effortSupport({"low", "medium", "xhigh"}),
                     budgetSupport(0, 262144)}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"enableThinking", false}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"enableThinking", true}, {"reasoningEffort", "low"}}}},
            Json{{"id", "medium"},
                 {"settings", Json{{"enableThinking", true}, {"reasoningEffort", "medium"}}}},
            Json{{"id", "xhigh"},
                 {"settings", Json{{"enableThinking", true}, {"reasoningEffort", "xhigh"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/chat", "qwen3.7-plus", 300000),
                    {toggleSupport(), budgetSupport(0, 262144)}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"enableThinking", false}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 32000}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 63999}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/zai/chat", "glm-5.3"),
                    {toggleSupport(), effortSupport({"low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"thinking",
                                    Json{{"type", "enabled"}, {"clear_thinking", false}}},
                                   {"reasoningEffort", "low"}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"thinking",
                                    Json{{"type", "enabled"}, {"clear_thinking", false}}},
                                   {"reasoningEffort", "high"}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking",
                                    Json{{"type", "enabled"}, {"clear_thinking", false}}},
                                   {"reasoningEffort", "max"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/zai/chat", "glm-4.7"), {toggleSupport()}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "thinking"},
                 {"settings", Json{{"thinking",
                                    Json{{"type", "enabled"}, {"clear_thinking", false}}}}}},
        }));
}

TEST_CASE("spells Bedrock Converse Claude budgets as a thinking setting", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/amazon-bedrock",
                          "us.anthropic.claude-haiku-4-5-20251001-v1:0", 64000),
                    {budgetSupport(1024)}) ==
        Json::array({
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 31999}}}}}},
        }));
}

TEST_CASE("spells Bedrock Converse effort for Grok and Nova", "[variant]") {
  const std::vector<Support> supports = {effortSupport({"low", "xhigh"})};
  CHECK(resolveJson(model("@opencode/ai/providers/amazon-bedrock", "us.xai.grok-4.6"), supports) ==
        Json::array({
            Json{{"id", "low"},
                 {"body", Json{{"additionalModelRequestFields",
                                Json{{"reasoning", Json{{"effort", "low"}}}}}}}},
            Json{{"id", "xhigh"},
                 {"body", Json{{"additionalModelRequestFields",
                                Json{{"reasoning", Json{{"effort", "xhigh"}}}}}}}},
        }));
  CHECK(resolveJson(model("@opencode/ai/providers/amazon-bedrock", "us.amazon.nova-2-lite-v1:0"), supports) ==
        Json::array({
            Json{{"id", "low"},
                 {"body", Json{{"additionalModelRequestFields",
                                Json{{"reasoningConfig",
                                      Json{{"type", "enabled"}, {"maxReasoningEffort", "low"}}}}}}}},
            Json{{"id", "xhigh"},
                 {"body", Json{{"additionalModelRequestFields",
                                Json{{"reasoningConfig",
                                      Json{{"type", "enabled"}, {"maxReasoningEffort", "xhigh"}}}}}}}},
        }));
}

TEST_CASE("caps Alibaba thinking budget variants at 64k", "[variant]") {
  const std::vector<Support> supports = {toggleSupport(), budgetSupport()};
  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/chat", "kimi-k2.6", 262144), supports) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"enableThinking", false}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 32000}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 63999}}}},
        }));
  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/messages", "kimi-k2.6", 262144), supports) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 32000}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 63999}}}}}},
        }));
  CHECK(resolveJson(model("@opencode/ai/providers/alibaba/chat", "kimi-k2.5", 32768), supports) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"enableThinking", false}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 16384}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"enableThinking", true}, {"thinkingBudget", 32767}}}},
        }));
}

TEST_CASE("spells Workers AI thinking controls through the chat template", "[variant]") {
  const std::string pkg = "@opencode/ai/providers/cloudflare-workers-ai";
  const Json off = Json{{"body", Json{{"chat_template_kwargs",
                                       Json{{"enable_thinking", false}, {"thinking", false}}}}}};
  const Json on = Json{{"body", Json{{"chat_template_kwargs",
                                      Json{{"enable_thinking", true}, {"thinking", true}}}}}};
  CHECK(resolveJson(model(pkg, "@cf/deepseek-ai/deepseek-v4-flash-0731"),
                    {effortSupport({"none", "low", "high", "max"})}) ==
        Json::array({
            withId(off, "none"),
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
            Json{{"id", "max"}, {"settings", Json{{"reasoningEffort", "max"}}}},
        }));
  CHECK(resolveJson(model(pkg, "@cf/zai-org/glm-4.7-flash"), {toggleSupport()}) ==
        Json::array({withId(off, "none"), withId(on, "thinking")}));
  CHECK(resolveJson(model(pkg, "@cf/qwen/qwen3.8-27b"),
                    {toggleSupport(), effortSupport({"low", "medium", "xhigh"})}) ==
        Json::array({
            withId(off, "none"),
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "medium"}, {"settings", Json{{"reasoningEffort", "medium"}}}},
            Json{{"id", "xhigh"}, {"settings", Json{{"reasoningEffort", "xhigh"}}}},
        }));
}

TEST_CASE("spells Cohere native thinking and compatibility effort variants", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/cohere", "command-a-reasoning-08-2025", 32000),
                    {toggleSupport(), budgetSupport(1)}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"tokenBudget", 16000}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"tokenBudget", 31999}}}}}},
        }));
  CHECK(resolveJson(model("@opencode/ai/providers/cohere/chat", "north-mini-code-1-0"),
                    {effortSupport({"none", "high"})}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"reasoningEffort", "none"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
        }));
}

TEST_CASE("spells Chat Completions variants for hosting providers", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/digitalocean", "openai-gpt-5-nano", std::nullopt,
                          "digitalocean"),
                    {effortSupport({"minimal", "low", "medium", "high"})}) ==
        Json::array({
            Json{{"id", "minimal"}, {"settings", Json{{"reasoningEffort", "minimal"}}}},
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "medium"}, {"settings", Json{{"reasoningEffort", "medium"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/openai-compatible",
                          "deepseek-ai/deepseek-v4-pro", std::nullopt, "nvidia"),
                    {effortSupport({"none", "high", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"body", Json{{"chat_template_kwargs", Json{{"thinking", false}}}}}},
            Json{{"id", "high"},
                 {"body", Json{{"chat_template_kwargs",
                                Json{{"thinking", true}, {"reasoning_effort", "high"}}}}}},
            Json{{"id", "max"},
                 {"body", Json{{"chat_template_kwargs",
                                Json{{"thinking", true}, {"reasoning_effort", "max"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/openai-compatible", "moonshotai/kimi-k2.6",
                          std::nullopt, "nvidia"),
                    {effortSupport({"none", "low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"body", Json{{"chat_template_kwargs", Json{{"thinking", false}}}}}},
            Json{{"id", "thinking"},
                 {"body", Json{{"chat_template_kwargs", Json{{"thinking", true}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/openai-compatible", "moonshotai/kimi-k3",
                          std::nullopt, "nvidia"),
                    {toggleSupport(), effortSupport({"low", "high", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"body", Json{{"chat_template_kwargs", Json{{"thinking", false}}}}}},
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
            Json{{"id", "max"}, {"settings", Json{{"reasoningEffort", "max"}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/openai-compatible", "minimaxai/minimax-m3",
                          std::nullopt, "nvidia"),
                    {toggleSupport()}) ==
        Json::array({
            Json{{"id", "none"},
                 {"body", Json{{"chat_template_kwargs", Json{{"thinking_mode", "disabled"}}}}}},
            Json{{"id", "thinking"},
                 {"body", Json{{"chat_template_kwargs", Json{{"thinking_mode", "enabled"}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/baseten", "zai-org/GLM-5.2"),
                    {effortSupport({"none", "high", "max"})}) ==
        Json::array({
            Json{{"id", "none"},
                 {"settings", Json{{"reasoningEffort", "none"}}},
                 {"body", Json{{"chat_template_args", Json{{"enable_thinking", false}}}}}},
            Json{{"id", "high"},
                 {"settings", Json{{"reasoningEffort", "high"}}},
                 {"body", Json{{"chat_template_args", Json{{"enable_thinking", true}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"reasoningEffort", "max"}}},
                 {"body", Json{{"chat_template_args", Json{{"enable_thinking", true}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/baseten", "moonshotai/Kimi-K2.6"),
                    {toggleSupport()}) ==
        Json::array({
            Json{{"id", "none"},
                 {"body", Json{{"chat_template_args", Json{{"enable_thinking", false}}}}}},
            Json{{"id", "thinking"},
                 {"body", Json{{"chat_template_args", Json{{"enable_thinking", true}}}}}},
        }));

  CHECK(resolveJson(model("@opencode/ai/providers/deepinfra", "zai-org/GLM-5.2"),
                    {toggleSupport(), effortSupport({"low", "high", "xhigh"})}) ==
        Json::array({
            Json{{"id", "none"}, {"body", Json{{"reasoning", Json{{"enabled", false}}}}}},
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
            Json{{"id", "xhigh"}, {"settings", Json{{"reasoningEffort", "xhigh"}}}},
        }));
}

TEST_CASE("spells GitLab Duo variants for gitlab-ai-provider routes", "[variant]") {
  const std::string pkg = "aisdk:gitlab-ai-provider";
  const auto gitlab = [&](const std::string &id, std::optional<int64_t> output = std::nullopt) {
    return model(pkg, id, output, "gitlab");
  };

  Json adaptive = Json::array();
  for (const auto &effort : {"low", "medium", "high", "xhigh", "max"}) {
    adaptive.push_back(Json{
        {"id", effort},
        {"settings", Json{{"thinking", Json{{"type", "adaptive"}, {"effort", effort}}}}},
    });
  }
  CHECK(resolveJson(gitlab("duo-chat-opus-5-5"),
                    {effortSupport({"low", "medium", "high", "xhigh", "max"})}) == adaptive);

  CHECK(resolveJson(gitlab("duo-chat-sonnet-5"),
                    {toggleSupport(), effortSupport({"low", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinking", Json{{"type", "disabled"}}}}}},
            Json{{"id", "low"},
                 {"settings", Json{{"thinking", Json{{"type", "adaptive"}, {"effort", "low"}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "adaptive"}, {"effort", "max"}}}}}},
        }));

  CHECK(resolveJson(gitlab("duo-chat-fable-5-1"), {toggleSupport(), effortSupport({"high"})}) ==
        Json::array({
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "adaptive"}, {"effort", "high"}}}}}},
        }));

  CHECK(resolveJson(gitlab("duo-chat-opus-4-5", 64000), {effortSupport()}) ==
        Json::array({
            Json{{"id", "high"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 16000}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"thinking", Json{{"type", "enabled"}, {"budgetTokens", 31999}}}}}},
        }));

  CHECK(resolveJson(gitlab("duo-chat-gpt-6-sol"), {effortSupport({"none", "low", "max"})}) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"reasoningEffort", "none"}}}},
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "max"}, {"settings", Json{{"reasoningEffort", "max"}}}},
        }));

  CHECK(resolveJson(gitlab("duo-chat-gpt-5-3-codex"), {effortSupport({"low"})}) ==
        Json::array({Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}}}));

  CHECK(resolveJson(gitlab("duo-chat-gpt-5-4"), {}) == Json::array());
  CHECK(resolveJson(gitlab("duo-workflow-opus-5-5"), {effortSupport()}) == Json::array());
}

TEST_CASE("spells reasoning variants for every bundled native package", "[variant]") {
  const std::vector<Support> supports = {toggleSupport(), effortSupport(), budgetSupport()};
  const std::vector<std::string> excludedSuffixes = {"/images", "/videos", "/decisions",
                                                     "/embeddings", "/speech", "/transcriptions"};
  std::vector<std::string> missing;
  for (const auto &packageName : lazycode::ai::provider_package_metadata::all()) {
    if (packageName == "@opencode/ai/providers/opencode") continue;
    bool excluded = false;
    for (const auto &suffix : excludedSuffixes) {
      if (packageName.ends_with(suffix)) {
        excluded = true;
        break;
      }
    }
    if (excluded) continue;
    if (lazycode::ai::variant::resolve(model(packageName, "test-model", 32000), supports).empty()) {
      missing.push_back(packageName);
    }
  }
  CHECK(missing == std::vector<std::string>{});
}

TEST_CASE("spells Mantle variants for the API each model is routed through", "[variant]") {
  CHECK(resolveJson(model("@opencode/ai/providers/amazon-bedrock/mantle/messages",
                          "anthropic.claude-opus-4-8"),
                    {effortSupport({"low", "max"})}) ==
        Json::array({
            Json{{"id", "low"},
                 {"settings", Json{{"effort", "low"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
            Json{{"id", "max"},
                 {"settings", Json{{"effort", "max"},
                                   {"thinking", Json{{"type", "adaptive"}, {"display", "summarized"}}}}}},
        }));
  CHECK(resolveJson(model("@opencode/ai/providers/amazon-bedrock/mantle/chat",
                          "openai.gpt-oss-120b"),
                    {effortSupport()}) ==
        Json::array({
            Json{{"id", "low"}, {"settings", Json{{"reasoningEffort", "low"}}}},
            Json{{"id", "medium"}, {"settings", Json{{"reasoningEffort", "medium"}}}},
            Json{{"id", "high"}, {"settings", Json{{"reasoningEffort", "high"}}}},
        }));
}

TEST_CASE("spells Google Interactions variants as thinking levels", "[variant]") {
  for (const auto &packageName : {"@opencode/ai/providers/google/interactions",
                                  "@opencode/ai/providers/google-vertex/interactions"}) {
    CHECK(resolveJson(model(packageName, "gemini-3.5-pro"),
                      {effortSupport({"low", "high"})}) ==
          Json::array({
              Json{{"id", "low"},
                   {"settings", Json{{"thinkingLevel", "low"}, {"thinkingSummaries", "auto"}}}},
              Json{{"id", "high"},
                   {"settings", Json{{"thinkingLevel", "high"}, {"thinkingSummaries", "auto"}}}},
          }));
  }
}

TEST_CASE("only adds Google Interactions thinking toggles for toggle-only models", "[variant]") {
  const std::string packageName = "@opencode/ai/providers/google/interactions";
  CHECK(resolveJson(model(packageName, "gemma-4-31b-it"),
                    lazycode::ai::variant::supports(reasoning(Json{{"supported", true}, {"toggle", true}}))) ==
        Json::array({
            Json{{"id", "none"}, {"settings", Json{{"thinkingLevel", "minimal"}}}},
            Json{{"id", "thinking"},
                 {"settings", Json{{"thinkingLevel", "high"}, {"thinkingSummaries", "auto"}}}},
        }));
  CHECK(resolveJson(model(packageName, "gemini-2.5-flash"),
                    lazycode::ai::variant::supports(reasoning(Json{
                        {"supported", true},
                        {"toggle", true},
                        {"budget", Json{{"min", 0}, {"max", 24576}}},
                    }))) == Json::array());
}

TEST_CASE("reads models.dev v2 reasoning as variant support", "[variant]") {
  CHECK(lazycode::ai::variant::supports(reasoning(Json{{"supported", false}})) ==
        std::vector<Support>{});
  CHECK(lazycode::ai::variant::supports(reasoning(Json{{"supported", true}})) ==
        std::vector<Support>{});
  CHECK(lazycode::ai::variant::supports(reasoning(Json{
            {"supported", true},
            {"toggle", true},
            {"effort", Json::array({"default", "low"})},
            {"budget", Json{{"min", 1024}, {"max", 8000}}},
        })) ==
        std::vector<Support>{
            toggleSupport(),
            effortSupport({"low"}),
            budgetSupport(1024, 8000),
        });
}
