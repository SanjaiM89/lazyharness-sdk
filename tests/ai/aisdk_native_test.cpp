#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ai/aisdk_native.hpp"
#include "ai/provider_package_metadata.hpp"

using namespace lazycode::ai::aisdk_native;
using lazycode::schema::Json;
using Headers = std::map<std::string, std::string>;

namespace {

Json j(const char *text) { return Json::parse(text); }

RewriteContext contextFor(const std::string &providerID, const std::string &specifier,
                          const std::string &modelID = "test-model") {
  RewriteContext input;
  input.providerID = providerID;
  input.modelID = modelID;
  input.specifier = specifier;
  input.builtins = lazycode::ai::provider_package_metadata::all();
  return input;
}

std::optional<Target> map(const std::string &packageName, const Json &settings,
                          const std::string &modelID = "test-model",
                          const std::string &providerID = "test-provider") {
  Target target;
  target.package = "aisdk:" + packageName;
  target.settings = settings;
  rewrite(target, contextFor(providerID, *target.package, modelID));
  if (target.package && target.package->starts_with("aisdk:")) return std::nullopt;
  return target;
}

Target expectedTarget(std::string package, Json settings) {
  Target target;
  target.package = std::move(package);
  target.settings = std::optional<Json>(std::move(settings));
  return target;
}

void checkTarget(const std::optional<Target> &actual, const Target &expected) {
  REQUIRE(actual.has_value());
  CHECK(actual->package == expected.package);
  CHECK(actual->settings == expected.settings);
  CHECK(actual->headers == expected.headers);
  CHECK(actual->body == expected.body);
  CHECK(actual->variants == expected.variants);
}

}  // namespace

TEST_CASE("keeps Cloudflare AI Gateway models on its native gateway package") {
  for (const auto &name :
       {"ai-gateway-provider", "@ai-sdk/openai", "@ai-sdk/anthropic", "@ai-sdk/openai-compatible"}) {
    const auto result = map(name, Json::object(), "openai/gpt-5.4", "cloudflare-ai-gateway");
    REQUIRE(result.has_value());
    CHECK(result->package == std::optional<std::string>("@opencode/ai/providers/cloudflare-ai-gateway"));
  }
}

TEST_CASE("maps Vercel AI Gateway packages to native routes") {
  checkTarget(
      map("@ai-sdk/gateway",
          j(R"({
            "apiKey": "secret",
            "headers": {"x-gateway": "test"},
            "extraBody": {"custom": true},
            "gateway": {"order": ["anthropic"]},
            "reasoningEffort": "high"
          })"),
          "anthropic/claude-sonnet-5.5", "vercel"),
      Target{
          .package = "@opencode/ai/providers/vercel-ai-gateway",
          .settings = j(R"({
            "apiKey": "secret",
            "gateway": {"order": ["anthropic"]},
            "reasoningEffort": "high"
          })"),
          .headers = Headers{{"x-gateway", "test"}},
          .body = j(R"({"custom": true})"),
      });
}

TEST_CASE("maps OpenAI-family packages and request options to native providers") {
  checkTarget(
      map("@ai-sdk/openai", j(R"({
        "apiKey": "secret",
        "baseURL": "https://api.meta.ai/v1",
        "organization": "org",
        "reasoningEffort": "xhigh",
        "reasoningSummary": "auto",
        "include": ["reasoning.encrypted_content"],
        "truncation": "auto"
      })")),
      expectedTarget("@opencode/ai/providers/openai", j(R"({
        "apiKey": "secret",
        "baseURL": "https://api.meta.ai/v1",
        "reasoningEffort": "xhigh",
        "reasoningSummary": "auto",
        "include": ["reasoning.encrypted_content"],
        "truncation": "auto",
        "organization": "org"
      })")));
  checkTarget(
      map("@ai-sdk/openai-compatible", j(R"({
        "baseURL": "https://example.com/v1",
        "reasoningEffort": "high"
      })")),
      expectedTarget("@opencode/ai/providers/openai-compatible", j(R"({
        "baseURL": "https://example.com/v1",
        "provider": "test-provider",
        "reasoningEffort": "high"
      })")));
}

TEST_CASE("maps Anthropic settings and request options to the native provider") {
  checkTarget(
      map("@ai-sdk/anthropic", j(R"({
        "authToken": "token",
        "baseURL": "https://anthropic.example/v1",
        "thinking": {"type": "adaptive", "display": "summarized"},
        "effort": "high"
      })")),
      expectedTarget("@opencode/ai/providers/anthropic", j(R"({
        "authToken": "token",
        "baseURL": "https://anthropic.example/v1",
        "thinking": {"type": "adaptive", "display": "summarized"},
        "effort": "high"
      })")));
}

TEST_CASE("maps Cerebras, DeepInfra, Groq, and Together AI settings, headers, and reasoning options to native providers") {
  for (const auto &name : {"cerebras", "deepinfra", "groq", "togetherai"}) {
    const std::string package = std::string("@ai-sdk/") + name;
    const std::string baseURL = std::string("https://") + name + ".example/v1";
    Target expected = expectedTarget(std::string("@opencode/ai/providers/") + name,
                                     j(R"({"apiKey": "secret"})"));
    expected.settings = std::optional<Json>(Json{{"apiKey", "secret"},
                             {"baseURL", baseURL},
                             {"reasoningEffort", "high"},
                             {"customOption", j(R"({"enabled": true})")}});
    expected.headers = Headers{{"x-provider", name}};
    checkTarget(map(package,
                    Json{{"apiKey", "secret"},
                         {"baseURL", baseURL},
                         {"headers", Json{{"x-provider", name}}},
                         {"reasoningEffort", "high"},
                         {"customOption", Json{{"enabled", true}}}}),
                expected);

    const auto empty = map(package, Json::object());
    REQUIRE(empty.has_value());
    CHECK(empty->package == std::optional<std::string>(std::string("@opencode/ai/providers/") + name));
    REQUIRE(empty->settings.has_value());
    CHECK(empty->settings->empty());
    CHECK_FALSE(empty->headers.has_value());
    CHECK_FALSE(empty->body.has_value());
  }
}

TEST_CASE("maps supported Mistral settings and request overlays to the native provider") {
  checkTarget(
      map("@ai-sdk/mistral", j(R"({
        "apiKey": "secret",
        "baseURL": "https://mistral.example/v1",
        "headers": {"x-provider": "mistral"},
        "extraBody": {"custom": {"enabled": true}},
        "safePrompt": false,
        "documentImageLimit": 4,
        "documentPageLimit": 12,
        "parallelToolCalls": false,
        "promptCacheKey": "session-123",
        "reasoningEffort": "high",
        "promptMode": "reasoning"
      })")),
      Target{
          .package = "@opencode/ai/providers/mistral",
          .settings = j(R"({
            "apiKey": "secret",
            "baseURL": "https://mistral.example/v1",
            "safePrompt": false,
            "documentImageLimit": 4,
            "documentPageLimit": 12,
            "parallelToolCalls": false,
            "promptCacheKey": "session-123",
            "reasoningEffort": "high",
            "promptMode": "reasoning"
          })"),
          .headers = Headers{{"x-provider", "mistral"}},
          .body = j(R"({"custom": {"enabled": true}})"),
      });
}

TEST_CASE("maps both models.dev Cohere packages to native routes") {
  checkTarget(map("@ai-sdk/cohere",
                  j(R"({"apiKey": "secret", "thinking": {"type": "enabled", "tokenBudget": 1024}})"),
                  "command-a-reasoning-08-2025", "cohere"),
              expectedTarget("@opencode/ai/providers/cohere",
                             j(R"({"apiKey": "secret", "thinking": {"type": "enabled", "tokenBudget": 1024}})")));
  checkTarget(map("@ai-sdk/openai-compatible",
                  j(R"({"baseURL": "https://api.cohere.ai/compatibility/v1", "reasoningEffort": "high"})"),
                  "north-mini-code-1-0", "cohere"),
              expectedTarget("@opencode/ai/providers/cohere/chat",
                             j(R"({"baseURL": "https://api.cohere.ai/compatibility/v1", "reasoningEffort": "high"})")));
}

TEST_CASE("maps both models.dev Bedrock packages to native providers") {
  checkTarget(map("@ai-sdk/amazon-bedrock", j(R"({"region": "us-east-1"})")),
              expectedTarget("@opencode/ai/providers/amazon-bedrock", j(R"({"region": "us-east-1"})")));
  checkTarget(map("@ai-sdk/amazon-bedrock/mantle", j(R"({"region": "us-east-1"})"), "openai.gpt-oss-120b"),
              expectedTarget("@opencode/ai/providers/amazon-bedrock/mantle/chat", j(R"({"region": "us-east-1"})")));
  checkTarget(
      map("@ai-sdk/amazon-bedrock/mantle", j(R"({"region": "us-east-1", "profile": "sso"})"),
          "anthropic.claude-opus-4-8"),
      expectedTarget("@opencode/ai/providers/amazon-bedrock/mantle/messages",
                     j(R"({"region": "us-east-1", "profile": "sso"})")));
}

TEST_CASE("translates settings for every bundled native package named in config") {
  const auto rewriteTarget = [](const std::string &specifier, const Json &settings,
                                const std::string &modelID = "test-model") {
    Target target;
    target.package = specifier;
    target.settings = settings;
    rewrite(target, contextFor("test-provider", specifier, modelID));
    return target;
  };

  for (const auto &specifier : lazycode::ai::provider_package_metadata::all()) {
    const auto target = rewriteTarget(specifier, Json{{"headers", Json{{"x-test", "value"}}}});
    CHECK(target.headers == std::optional<Headers>(Headers{{"x-test", "value"}}));
  }
  const auto mantle = rewriteTarget("@opencode/ai/providers/amazon-bedrock/mantle",
                                    Json{{"bearerToken", "token"}}, "anthropic.claude-opus-4-8");
  CHECK(mantle.package == std::optional<std::string>("@opencode/ai/providers/amazon-bedrock/mantle/messages"));
  REQUIRE(mantle.settings.has_value());
  CHECK(mantle.settings->at("apiKey") == Json("token"));

  CHECK(rewriteTarget("@opencode/ai/providers/amazon-bedrock-mantle", Json::object(), "openai.gpt-oss-120b")
            .package == std::optional<std::string>("@opencode/ai/providers/amazon-bedrock/mantle/chat"));
  for (const auto &name : {"chat", "responses", "interactions", "mistral"}) {
    const std::string specifier = std::string("@opencode/ai/providers/google-vertex-") + name;
    CHECK(rewriteTarget(specifier, Json::object()).package ==
          std::optional<std::string>(std::string("@opencode/ai/providers/google-vertex/") + name));
  }
  CHECK(rewriteTarget("@opencode/ai/providers/azure", Json{{"useCompletionUrls", true}}).package ==
        std::optional<std::string>("@opencode/ai/providers/azure/chat"));
}

TEST_CASE("maps Azure deployments and settings to native routes") {
  const Json settings = j(R"({
    "apiKey": "secret",
    "resourceName": "resource",
    "apiVersion": "2025-01-01-preview",
    "queryParams": {"feature": "enabled"},
    "useDeploymentBasedUrls": true,
    "reasoningEffort": "high"
  })");
  checkTarget(map("@ai-sdk/azure", settings, "deployment"),
              expectedTarget("@opencode/ai/providers/azure/responses", settings));

  Json chatSettings = settings;
  chatSettings["useCompletionUrls"] = true;
  const auto chat = map("@ai-sdk/azure", chatSettings, "custom-deployment");
  REQUIRE(chat.has_value());
  CHECK(chat->package == std::optional<std::string>("@opencode/ai/providers/azure/chat"));
  REQUIRE(chat->settings.has_value());
  CHECK_FALSE(chat->settings->contains("useCompletionUrls"));

  Context context;
  context.providerID = "azure";
  context.shape = Shape::completions;
  CHECK(native("@ai-sdk/azure", context) == std::optional<std::string>("@opencode/ai/providers/azure/chat"));
}

TEST_CASE("maps Bedrock provider and request options") {
  checkTarget(
      map("@ai-sdk/amazon-bedrock",
          j(R"({
            "region": "us-east-1",
            "topP": 0.8,
            "headers": {"x-test": "value"},
            "additionalModelRequestFields": {
              "existing": true,
              "anthropic_beta": ["existing-beta"],
              "output_config": {"format": "text"}
            },
            "reasoningConfig": {"type": "adaptive", "display": "summarized", "maxReasoningEffort": "high"},
            "anthropicBeta": ["context-1m-2025-08-07"],
            "serviceTier": "priority"
          })"),
          "anthropic.claude-sonnet-4-6-v1"),
      Target{
          .package = "@opencode/ai/providers/amazon-bedrock",
          .settings = j(R"({"region": "us-east-1", "topP": 0.8})"),
          .headers = Headers{{"x-test", "value"}},
          .body = j(R"({
            "additionalModelRequestFields": {
              "existing": true,
              "anthropic_beta": ["existing-beta", "context-1m-2025-08-07"],
              "thinking": {"type": "adaptive", "display": "summarized"},
              "output_config": {"format": "text", "effort": "high"}
            },
            "serviceTier": {"type": "priority"}
          })"),
      });

  const auto nova = map("@ai-sdk/amazon-bedrock",
                       j(R"({"reasoningConfig": {"type": "enabled", "maxReasoningEffort": "max"}})"),
                       "amazon.nova-2-lite-v1:0");
  REQUIRE(nova.has_value());
  CHECK(nova->body ==
        std::optional<Json>(j(R"({
          "additionalModelRequestFields": {
            "reasoningConfig": {"type": "enabled", "maxReasoningEffort": "max"}
          }
        })")));

  checkTarget(map("@ai-sdk/amazon-bedrock",
                  j(R"({"reasoningConfig": {"type": "enabled", "budgetTokens": 12000}})"),
                  "anthropic.claude-sonnet-4-5-20250929-v1:0"),
              expectedTarget("@opencode/ai/providers/amazon-bedrock",
                             j(R"({"thinking": {"type": "enabled", "budgetTokens": 12000}})")));

  const auto oss = map("@ai-sdk/amazon-bedrock", j(R"({"reasoningConfig": {"maxReasoningEffort": "high"}})"),
                       "openai.gpt-oss-120b-1:0");
  REQUIRE(oss.has_value());
  CHECK(oss->body ==
        std::optional<Json>(j(R"({"additionalModelRequestFields": {"reasoning_effort": "high"}})")));

  for (const auto &modelID : {"global.openai.gpt-5.6-sol", "us.openai.gpt-5.6-sol", "us.openai.gpt-6-astra"}) {
    const auto nested = map("@ai-sdk/amazon-bedrock",
                            j(R"({"reasoningConfig": {"maxReasoningEffort": "none"}})"), modelID);
    REQUIRE(nested.has_value());
    CHECK(nested->body ==
          std::optional<Json>(j(R"({"additionalModelRequestFields": {"reasoning": {"effort": "none"}}})")));
  }
  const auto mergedReasoning = map("@ai-sdk/amazon-bedrock",
                                   j(R"({
                                     "reasoningConfig": {"maxReasoningEffort": "high"},
                                     "additionalModelRequestFields": {"reasoning": {"summary": "auto"}}
                                   })"),
                                   "us.openai.gpt-5.6-sol");
  REQUIRE(mergedReasoning.has_value());
  CHECK(mergedReasoning->body == std::optional<Json>(j(R"({
    "additionalModelRequestFields": {"reasoning": {"summary": "auto", "effort": "high"}}
  })")));
}

TEST_CASE("maps Bedrock Mantle models to their supported native APIs") {
  const Json settings = j(R"({
    "bearerToken": "token",
    "region": "us-west-2",
    "baseURL": "https://mantle.test/v1",
    "headers": {"x-test": "value"},
    "reasoningEffort": "high",
    "reasoningSummary": "auto",
    "include": ["reasoning.encrypted_content"]
  })");
  checkTarget(map("@ai-sdk/amazon-bedrock/mantle", settings, "openai.gpt-oss-120b"),
              Target{
                  .package = "@opencode/ai/providers/amazon-bedrock/mantle/chat",
                  .settings = j(R"({
                    "apiKey": "token",
                    "baseURL": "https://mantle.test/v1",
                    "region": "us-west-2",
                    "reasoningEffort": "high",
                    "reasoningSummary": "auto",
                    "include": ["reasoning.encrypted_content"]
                  })"),
                  .headers = Headers{{"x-test", "value"}},
              });
  for (const auto &modelID : {"openai.gpt-oss-safeguard-20b", "openai.gpt-oss-safeguard-120b"}) {
    const auto result = map("@ai-sdk/amazon-bedrock/mantle", settings, modelID);
    REQUIRE(result.has_value());
    CHECK(result->package == std::optional<std::string>("@opencode/ai/providers/amazon-bedrock/mantle/chat"));
  }
  const auto regional = map("@ai-sdk/amazon-bedrock/mantle",
                           j(R"({
                             "region": "us-west-2",
                             "baseURL": "https://bedrock-mantle.${AWS_REGION}.api.aws/openai/v1"
                           })"),
                           "openai.gpt-5.5");
  REQUIRE(regional.has_value());
  REQUIRE(regional->settings.has_value());
  CHECK(regional->settings->at("baseURL") == Json("https://bedrock-mantle.us-west-2.api.aws/openai/v1"));
}

TEST_CASE("maps static Bedrock Mantle credentials without leaking connection options") {
  checkTarget(
      map("@ai-sdk/amazon-bedrock/mantle",
          j(R"({
            "credentials": {
              "accessKeyId": "key",
              "secretAccessKey": "secret",
              "sessionToken": "session",
              "region": "eu-west-1"
            },
            "baseURL": "https://bedrock-mantle.${AWS_REGION}.api.aws/v1",
            "credentialProvider": "ignored",
            "store": false
          })"),
          "openai.gpt-oss-120b"),
      expectedTarget("@opencode/ai/providers/amazon-bedrock/mantle/chat", j(R"({
        "credentials": {
          "accessKeyId": "key",
          "secretAccessKey": "secret",
          "sessionToken": "session",
          "region": "eu-west-1"
        },
        "baseURL": "https://bedrock-mantle.eu-west-1.api.aws/v1",
        "store": false
      })")));
}

TEST_CASE("forwards Bedrock profile and auth mode for the default credential chain") {
  checkTarget(
      map("@ai-sdk/amazon-bedrock", j(R"({"profile": "work", "auth": "sigv4", "region": "eu-west-1"})"),
          "anthropic.claude"),
      expectedTarget("@opencode/ai/providers/amazon-bedrock",
                     j(R"({"profile": "work", "auth": "sigv4", "region": "eu-west-1"})")));
  checkTarget(map("@ai-sdk/amazon-bedrock", j(R"({"auth": "bogus"})"), "anthropic.claude"),
              expectedTarget("@opencode/ai/providers/amazon-bedrock", Json::object()));
}

TEST_CASE("maps the legacy Bedrock endpoint override") {
  const auto result = map("@ai-sdk/amazon-bedrock/mantle",
                          j(R"({
                            "bearerToken": "token",
                            "endpoint": "https://mantle.private/v1",
                            "region": "us-east-1"
                          })"),
                          "openai.gpt-oss-120b");
  REQUIRE(result.has_value());
  REQUIRE(result->settings.has_value());
  CHECK(result->settings->at("baseURL") == Json("https://mantle.private/v1"));
}

TEST_CASE("maps OpenRouter settings to native destinations") {
  checkTarget(
      map("@openrouter/ai-sdk-provider", j(R"({
        "appName": "OpenCode",
        "appUrl": "https://opencode.ai",
        "headers": {
          "x-openrouter-title": "Configured",
          "x-provider-api-keys": "Configured BYOK"
        },
        "api_keys": {"anthropic": "provider-key"},
        "extraBody": {"transforms": ["middle-out"]},
        "models": ["anthropic/claude-sonnet-4.6"],
        "provider": {"only": ["anthropic"], "require_parameters": true},
        "reasoning": {"effort": "high"},
        "future_option": {"enabled": true}
      })")),
      Target{
          .package = "@opencode/ai/providers/openrouter",
          .settings = j(R"({
            "models": ["anthropic/claude-sonnet-4.6"],
            "provider": {"only": ["anthropic"], "require_parameters": true},
            "reasoning": {"effort": "high"},
            "future_option": {"enabled": true}
          })"),
          .headers = Headers{
              {"x-openrouter-title", "Configured"},
              {"HTTP-Referer", "https://opencode.ai"},
              {"x-provider-api-keys", "Configured BYOK"},
          },
          .body = j(R"({"transforms": ["middle-out"]})"),
      });
}

TEST_CASE("maps every Google thinking setting") {
  checkTarget(
      map("@ai-sdk/google", j(R"({
        "cachedContent": "cachedContents/example",
        "safetySettings": [{"category": "HARM_CATEGORY_HARASSMENT", "threshold": "BLOCK_NONE"}],
        "serviceTier": "flex",
        "thinkingConfig": {
          "thinkingBudget": 0,
          "includeThoughts": false,
          "thinkingLevel": "high"
        }
      })")),
      expectedTarget("@opencode/ai/providers/google", j(R"({
        "cachedContent": "cachedContents/example",
        "safetySettings": [{"category": "HARM_CATEGORY_HARASSMENT", "threshold": "BLOCK_NONE"}],
        "serviceTier": "flex",
        "thinkingConfig": {
          "thinkingBudget": 0,
          "includeThoughts": false,
          "thinkingLevel": "high"
        }
      })")));
}

TEST_CASE("maps Google thinking settings independently") {
  for (const auto &thinkingConfig : {j(R"({"thinkingBudget": -1})"), j(R"({"includeThoughts": true})"),
                                    j(R"({"thinkingLevel": "medium"})")}) {
    const auto result = map("@ai-sdk/google", Json{{"thinkingConfig", thinkingConfig}});
    REQUIRE(result.has_value());
    REQUIRE(result->settings.has_value());
    CHECK(result->settings->at("thinkingConfig") == thinkingConfig);
  }
}

TEST_CASE("maps Vertex Gemini settings to the native Gemini route") {
  checkTarget(
      map("@ai-sdk/google-vertex", j(R"({
        "accessToken": "vertex-token",
        "baseURL": "https://vertex.example/v1",
        "headers": {"x-test": "value"},
        "labels": {"component": "opencode", "environment": "test"},
        "location": "eu",
        "project": "vertex-project",
        "thinkingConfig": {"thinkingLevel": "high"}
      })")),
      Target{
          .package = "@opencode/ai/providers/google-vertex",
          .settings = j(R"({
            "accessToken": "vertex-token",
            "baseURL": "https://vertex.example/v1",
            "location": "eu",
            "project": "vertex-project",
            "labels": {"component": "opencode", "environment": "test"},
            "thinkingConfig": {"thinkingLevel": "high"}
          })"),
          .headers = Headers{{"x-test", "value"}},
      });
}

TEST_CASE("maps Vertex Anthropic settings to native Messages") {
  checkTarget(
      map("@ai-sdk/google-vertex/anthropic", j(R"({
        "accessToken": "vertex-token",
        "baseURL": "https://vertex.example/v1",
        "headers": {"x-test": "value"},
        "location": "eu",
        "project": "vertex-project",
        "thinking": {"type": "adaptive", "display": "summarized"},
        "effort": "high"
      })")),
      Target{
          .package = "@opencode/ai/providers/google-vertex/messages",
          .settings = j(R"({
            "accessToken": "vertex-token",
            "baseURL": "https://vertex.example/v1",
            "location": "eu",
            "project": "vertex-project",
            "thinking": {"type": "adaptive", "display": "summarized"},
            "effort": "high"
          })"),
          .headers = Headers{{"x-test", "value"}},
      });
}

TEST_CASE("maps supported xAI settings") {
  checkTarget(map("@ai-sdk/xai", j(R"({
    "apiKey": "secret",
    "baseURL": "https://xai.example/v1",
    "reasoningEffort": "custom",
    "store": true
  })")),
              expectedTarget("@opencode/ai/providers/xai", j(R"({
                "apiKey": "secret",
                "baseURL": "https://xai.example/v1",
                "reasoningEffort": "custom",
                "store": true
              })")));
}

TEST_CASE("parses specifiers without inherited package lookups") {
  struct Example {
    std::string specifier;
    std::string providerID;
    std::string expected;
  };
  const std::vector<Example> examples = {
      {"aisdk:constructor", "test-provider", "aisdk:constructor"},
      {"aisdk:toString", "test-provider", "aisdk:toString"},
      {"aisdk:__proto__", "test-provider", "aisdk:__proto__"},
      {"constructor", "test-provider", "constructor"},
      {"aisdk:toString", "cloudflare-ai-gateway", "aisdk:toString"},
      {"toString", "cloudflare-ai-gateway", "toString"},
      {"aisdk:name", "constructor", "aisdk:name"},
      {"name", "constructor", "name"},
      {"aisdk:@ai-sdk/openai", "toString", "@opencode/ai/providers/openai"},
      {"aisdk:@ai-sdk/openai", "cloudflare-ai-gateway", "@opencode/ai/providers/cloudflare-ai-gateway"},
      {"@opencode/ai/providers/google-vertex-chat", "test-provider", "@opencode/ai/providers/google-vertex/chat"},
  };
  for (const auto &example : examples) {
    Target target;
    target.package = example.specifier;
    target.settings = Json::object();
    rewrite(target, contextFor(example.providerID, example.specifier));
    CHECK(target.package == std::optional<std::string>(example.expected));
    if (isAISDK(example.specifier)) {
      Context context;
      context.providerID = example.providerID;
      const auto expectedNative = example.expected == example.specifier
                                      ? std::optional<std::string>{}
                                      : std::optional<std::string>(example.expected);
      CHECK(native(*packageName(std::optional<std::string>(example.specifier)), context) == expectedNative);
    }
  }
}

TEST_CASE("merges overlay records and headers with later entries winning") {
  CHECK_FALSE(mergeOverlay(std::nullopt, std::nullopt).has_value());
  CHECK(mergeOverlay(std::optional<Json>(Json{{"a", 1}}), std::nullopt) ==
        std::optional<Json>(Json{{"a", 1}}));
  CHECK(mergeOverlay(std::nullopt, std::optional<Json>(Json{{"b", 2}})) ==
        std::optional<Json>(Json{{"b", 2}}));
  CHECK(mergeOverlay(std::optional<Json>(j(R"({"a": {"x": 1, "y": 2}, "keep": true})")),
                     std::optional<Json>(j(R"({"a": {"y": 3, "z": 4}})"))) ==
        std::optional<Json>(j(R"({"a": {"x": 1, "y": 3, "z": 4}, "keep": true})")));
  CHECK(mergeOverlay(std::optional<Json>(Json{{"a", Json{{"x", 1}}}}),
                     std::optional<Json>(Json{{"a", 5}})) ==
        std::optional<Json>(Json{{"a", 5}}));

  CHECK_FALSE(mergeHeaders(std::nullopt, std::nullopt).has_value());
  CHECK(mergeHeaders(std::nullopt, Headers{{"X-One", "1"}}) == std::optional<Headers>(Headers{{"X-One", "1"}}));
  CHECK(mergeHeaders(Headers{{"X-One", "1"}}, Headers{{"x-one", "2"}, {"Two", "2"}}) ==
        std::optional<Headers>(Headers{{"x-one", "2"}, {"Two", "2"}}));
}

TEST_CASE("exposes SDK-only settings and remaps native options") {
  const std::set<std::string> expectedSdk = {
      "extraBody",          "forceReasoning",      "includeUsage",          "logitBias",
      "name",               "retrievalConfig",     "searchParameters",      "sendReasoning",
      "strictJsonSchema",   "structuredOutputMode", "structuredOutputs",    "supportsStructuredOutputs",
      "systemMessageMode",  "threshold",           "toolStreaming",
  };
  CHECK(std::set<std::string>(sdkSettings().begin(), sdkSettings().end()) == expectedSdk);

  const Json native = j(R"({
    "reasoningEffort": "high",
    "disableParallelToolUse": true,
    "parallelToolCalls": true,
    "logprobs": 5,
    "topLogprobs": 3,
    "logitBias": {"token": 1},
    "thinkingConfig": {"thinkingLevel": "high", "includeThoughts": true, "thinkingBudget": 10},
    "reasoningFormat": "parsed",
    "safePrompt": false,
    "unknownField": 42
  })");
  const std::vector<std::string> typed = {
      "reasoningEffort", "parallelToolCalls", "topLogprobs", "thinkingConfig",
      "thinkingLevel",   "thinkingSummaries", "includeReasoning", "safePrompt",
  };
  CHECK(nativeOptions(native, typed) == j(R"({
    "reasoningEffort": "high",
    "parallelToolCalls": true,
    "topLogprobs": 3,
    "thinkingConfig": {"thinkingLevel": "high", "includeThoughts": true, "thinkingBudget": 10},
    "thinkingLevel": "high",
    "thinkingSummaries": "auto",
    "includeReasoning": true,
    "safePrompt": false,
    "unknownField": 42
  })"));

  // Unlisted keys and wire options without a typed destination are sent as written.
  CHECK(nativeOptions(j(R"({"logprobs": 5, "thinkingConfig": {"thinkingBudget": 1}})"), {}) ==
        j(R"({"logprobs": 5, "thinkingConfig": {"thinkingBudget": 1}})"));
  // Direct and function options without a typed destination are dropped.
  CHECK(nativeOptions(j(R"({"reasoningEffort": "high", "disableParallelToolUse": true})"), {}).empty());
  CHECK(nativeOptions(j(R"({"reasoningFormat": "hidden"})"), {"includeReasoning"}) ==
        j(R"({"includeReasoning": false})"));
  CHECK(nativeOptions(j(R"({"logprobs": 4})"), {"topLogprobs"}) == j(R"({"topLogprobs": 4})"));
}
