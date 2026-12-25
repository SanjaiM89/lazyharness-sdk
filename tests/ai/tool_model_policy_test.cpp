#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

#include "ai/tool_model_policy.hpp"

using namespace lazycode::ai::tool_model_policy;
using lazycode::schema::model::Info;
using lazycode::schema::model::defaultInfo;

namespace {

Info makeModel(const std::string &providerID, const std::string &id) {
  return defaultInfo(providerID, id);
}

Info makeModel(const std::string &providerID, const std::string &id, const std::string &modelID) {
  Info info = defaultInfo(providerID, id);
  info.modelID = modelID;
  return info;
}

ModelTools policy(const Info *model, bool websearch = true, bool fullCodeMode = true) {
  return modelTools(model, websearch, fullCodeMode);
}

void requirePolicy(const ModelTools &actual, std::set<std::string> hidden) {
  REQUIRE(actual == ModelTools{std::move(hidden), {}});
}

}  // namespace

TEST_CASE("gives GPT-5+ patch and leaves file tools, shell, and websearch in Code Mode when fullCodeMode is on",
          "[tool-model-policy]") {
  for (const Info &model : {makeModel("openai", "gpt-5"), makeModel("azure", "dep", "gpt-6")})
    requirePolicy(policy(&model), {"edit", "glob", "grep", "webfetch", "write"});
}

TEST_CASE("keeps edit and write instead of patch for gpt-4 and gpt-oss models", "[tool-model-policy]") {
  for (const Info &model : {makeModel("openai", "gpt-4.1"), makeModel("openrouter", "openai/gpt-oss-120b"),
                            makeModel("azure", "gpt-dep", "gpt-4o")})
    requirePolicy(policy(&model), {"glob", "grep", "patch", "webfetch"});
}

TEST_CASE("leaves built-ins in Code Mode for all models when fullCodeMode is on", "[tool-model-policy]") {
  for (const Info &model : {makeModel("anthropic", "custom-sonnet"), makeModel("claude-agent", "opus"),
                            makeModel("deepseek", "deepseek-reasoner"), makeModel("zhipu", "glm-5.3"),
                            makeModel("google", "gemini-4-neon")})
    requirePolicy(policy(&model), {"glob", "grep", "patch", "webfetch"});
}

TEST_CASE("applies patch and websearch rules when fullCodeMode is off", "[tool-model-policy]") {
  const Info gpt5 = makeModel("openai", "gpt-5");
  requirePolicy(policy(&gpt5, true, false), {"edit", "write"});
  const Info opus = makeModel("claude-agent", "opus");
  requirePolicy(policy(&opus, false, false), {"patch", "websearch"});
}

TEST_CASE("handles absent models when fullCodeMode is on, hiding websearch when unavailable", "[tool-model-policy]") {
  requirePolicy(policy(nullptr, true, true), {"glob", "grep", "webfetch"});
  requirePolicy(policy(nullptr, false, true), {"glob", "grep", "webfetch", "websearch"});
}
