#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "ai/auth_source.hpp"
#include "ai/providers/anthropic.hpp"
#include "ai/providers/anthropic_compatible.hpp"
#include "ai/providers/cerebras.hpp"
#include "ai/providers/deepseek.hpp"
#include "ai/providers/fireworks.hpp"
#include "ai/providers/togetherai.hpp"
#include "ai/providers/groq.hpp"
#include "ai/route/client.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"
#include "ai/providers/open_responses_options.hpp"
#include "ai/providers/openai_options.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace {

namespace open_responses = lazycode::ai::providers::open_responses_options;
using Json = lazycode::schema::Json;

}  // namespace

TEST_CASE("stateless responses keep nothing stored and request encrypted reasoning", "[providers]") {
  const auto &options = open_responses::statelessResponses();
  REQUIRE(options.native.has_value());
  const Json expected{{"store", false}, {"include", Json::array({"reasoning.encrypted_content"})}};
  REQUIRE(*options.native == expected);
  REQUIRE(options.native == open_responses::statelessResponses().native);
}


namespace {

namespace ais = lazycode::ai::schema;
namespace api = lazycode::ai::api;
namespace route = lazycode::ai::route;
namespace provider = lazycode::ai::provider;
namespace anthropic = lazycode::ai::providers::anthropic;
namespace anthropic_compatible = lazycode::ai::providers::anthropic_compatible;
using lazycode::ai::provider::Settings;

std::string renderedPath(const lazycode::ai::model::Model &value) {
  const auto &apiValue = value.language->api;
  route::endpoint::Resolved<route::WireJson, route::Request> resolved;
  resolved.baseURL = api::baseURL(apiValue.host.baseURL, value.id);
  resolved.path = apiValue.wire->path;
  route::Request request;
  request.model = value;
  const auto rendered = route::endpoint::render(
      resolved, route::endpoint::EndpointInput<route::WireJson, route::Request>{request, route::WireJson::object()});
  REQUIRE(rendered.hasValue());
  return rendered.value().toString();
}

}  // namespace

TEST_CASE("maps Anthropic-compatible settings onto the executable model", "[providers][anthropic-compatible]") {
  Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  settings.baseURL = "https://messages.example.test/v1";
  settings.provider = "example";
  settings.headers = std::map<std::string, std::string>{{"x-application", "opencode"}};
  settings.body = Json{{"metadata", {{"user_id", "user_1"}}}};
  settings.extra = Json{{"effort", "low"}};

  const auto selected = anthropic_compatible::model("compatible-model", settings);
  REQUIRE(selected);
  const auto &model = selected.value();
  REQUIRE(model.provider == "example");
  REQUIRE(model.language->api.name == "messages");
  REQUIRE(model.language->api.wire->protocol.id == "anthropic-messages");
  REQUIRE(model.language->api.host.metadataKey == std::optional<std::string>("example"));
  REQUIRE(api::baseURL(model.language->api.host.baseURL, model.id) ==
          std::optional<std::string>("https://messages.example.test/v1"));
  REQUIRE(renderedPath(model) == "https://messages.example.test/v1/messages");
  REQUIRE(model.language->options.has_value());
  std::optional<std::map<std::string, std::string>> expectedHeaders =
      std::map<std::string, std::string>{{"x-application", "opencode"}};
  REQUIRE(model.language->options->http->headers == expectedHeaders);
  REQUIRE(model.language->options->http->body == std::optional<Json>(Json{{"metadata", {{"user_id", "user_1"}}}}));
  REQUIRE(model.language->options->native == std::optional<Json>(Json{{"effort", "low"}}));
}

TEST_CASE("Anthropic-compatible requires a base URL and rejects conflicting auth settings", "[providers][anthropic-compatible]") {
  Settings missing;
  missing.apiKey = provider::ApiKeySetting{std::string("fixture")};
  const auto noBase = anthropic_compatible::model("compatible-model", missing);
  REQUIRE_FALSE(noBase.hasValue());
  REQUIRE(ais::tag(noBase.error().reason) == "ProviderConfiguration");
  const auto &noBaseReason = std::get<ais::ProviderConfiguration>(noBase.error().reason);
  REQUIRE(noBaseReason.provider == "anthropic-compatible");
  REQUIRE(noBaseReason.message == "Anthropic-compatible providers require a baseURL");

  Settings conflict = missing;
  conflict.baseURL = "https://messages.example.test/v1";
  conflict.authToken = std::string("token");
  const auto both = anthropic_compatible::model("compatible-model", conflict);
  REQUIRE_FALSE(both.hasValue());
  REQUIRE(ais::tag(both.error().reason) == "ProviderConfiguration");
  const auto &bothReason = std::get<ais::ProviderConfiguration>(both.error().reason);
  REQUIRE(bothReason.provider == "anthropic-compatible");
  REQUIRE(bothReason.message == "Anthropic-compatible apiKey cannot be combined with authToken");
}

TEST_CASE("Anthropic-compatible metadata follows a named provider", "[providers][anthropic-compatible]") {
  Settings settings;
  settings.baseURL = "https://example.test/v1";
  settings.provider = "minimax";
  const auto built = anthropic_compatible::anthropicCompatible(settings);
  REQUIRE(built);
  const auto selected = built.value().language("model");
  REQUIRE(selected);
  REQUIRE(selected.value().provider == "minimax");
  REQUIRE(selected.value().language->api.host.metadataKey == std::optional<std::string>("minimax"));
}

TEST_CASE("maps Anthropic provider options onto the executable model", "[providers][anthropic]") {
  Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  settings.extra = Json{{"thinking", {{"type", "adaptive"}}}};
  const auto selected = anthropic::model("claude-sonnet-4-6", settings);
  REQUIRE(selected);
  REQUIRE(selected.value().provider == "anthropic");
  REQUIRE(selected.value().language->api.name == "messages");
  REQUIRE(selected.value().language->api.host.metadataKey == std::optional<std::string>("anthropic"));
  REQUIRE(selected.value().language->options.has_value());
  REQUIRE(selected.value().language->options->native ==
          std::optional<Json>(Json{{"thinking", {{"type", "adaptive"}}}}));
  // Package paths pass an explicit definition, so bundled facts are not read.
  REQUIRE(!selected.value().language->limits.has_value());
}

TEST_CASE("Anthropic bundled catalog supplies model facts", "[providers][anthropic]") {
  const auto built = anthropic::anthropic();
  REQUIRE(built);
  REQUIRE(std::find(built.value().models.begin(), built.value().models.end(), "claude-sonnet-4-6") !=
          built.value().models.end());
  const auto selected = built.value().language("claude-sonnet-4-6");
  REQUIRE(selected);
  const auto &model = selected.value();
  REQUIRE(model.provider == "anthropic");
  REQUIRE(api::baseURL(model.language->api.host.baseURL, model.id) ==
          std::optional<std::string>("https://api.anthropic.com/v1"));
  REQUIRE(renderedPath(model) == "https://api.anthropic.com/v1/messages?beta=true");
  REQUIRE(model.language->limits == ais::Limits{.context = 1000000, .output = 128000});
  REQUIRE(model.language->modalities ==
          ais::Modalities{.input = {"text", "image/jpeg", "image/png", "image/gif", "image/webp",
                                    "application/pdf"},
                          .output = {"text"}});
  REQUIRE(model.language->capabilities.has_value());
  REQUIRE(model.language->capabilities->tools->choice ==
          std::optional<std::vector<std::string>>({"auto", "none", "required", "tool"}));
  REQUIRE(model.language->capabilities->reasoning->toggle == std::optional<bool>(true));
  REQUIRE(model.language->capabilities->cache.has_value());
  const auto &cache = std::get<ais::Capabilities::Cache>(*model.language->capabilities->cache);
  const auto &explicitCache = std::get<ais::Capabilities::CacheExplicit>(*cache.explicit_);
  REQUIRE(explicitCache.minTokens == std::optional<double>(1024));
  REQUIRE(model.language->capabilities->temperature == std::optional<bool>(true));
  REQUIRE(model.language->capabilities->structuredOutput == std::optional<bool>(true));
  REQUIRE(model.language->cost.has_value());
  REQUIRE(model.language->cost->text->input->price == 3);
  REQUIRE(model.language->cost->text->output->price == 15);
  REQUIRE(model.language->cost->text->input->cache->read == std::optional<double>(0.3));
  const auto &write =
      std::get<std::vector<std::pair<std::string, double>>>(*model.language->cost->text->input->cache->write);
  REQUIRE(write.front() == std::pair<std::string, double>{"5m", 3.75});
}

TEST_CASE("Anthropic reads its key from the environment and uses bearer authToken", "[providers][anthropic]") {
  const auto envBuilt = anthropic::anthropic();
  REQUIRE(envBuilt);
  const auto envModel = envBuilt.value().language("claude-sonnet-4-6");
  REQUIRE(envModel);
  REQUIRE(envModel.value().auth.type == lazycode::ai::auth_source::Source::Type::env);
  REQUIRE(envModel.value().auth.vars == std::vector<std::string>{"ANTHROPIC_API_KEY"});

  Settings settings;
  settings.authToken = std::string("anthropic-token");
  const auto tokenBuilt = anthropic::anthropic(settings);
  REQUIRE(tokenBuilt);
  const auto tokenModel = tokenBuilt.value().language("claude-sonnet-4-6");
  REQUIRE(tokenModel);
  REQUIRE(tokenModel.value().auth.type == lazycode::ai::auth_source::Source::Type::custom);
  const auto handler = lazycode::ai::auth_source::handlerOf(tokenModel.value().auth);
  REQUIRE(handler.has_value());
  route::auth::AuthInput input;
  const auto headers = route::auth::toEffect(*handler)(input);
  REQUIRE(headers);
  REQUIRE(headers.value().get("authorization") == std::optional<std::string>("Bearer anthropic-token"));

  Settings conflict;
  conflict.apiKey = provider::ApiKeySetting{std::string("fixture")};
  conflict.authToken = std::string("token");
  const auto both = anthropic::model("claude-sonnet-4-6", conflict);
  REQUIRE_FALSE(both.hasValue());
  REQUIRE(ais::tag(both.error().reason) == "ProviderConfiguration");
  const auto &reason = std::get<ais::ProviderConfiguration>(both.error().reason);
  REQUIRE(reason.provider == "anthropic");
  REQUIRE(reason.message == "Anthropic apiKey cannot be combined with authToken");
}


namespace openai_options = lazycode::ai::providers::openai_options;

TEST_CASE("OpenAI GPT-5 defaults apply only to eligible reasoning models", "[providers][openai-options]") {
  REQUIRE(openai_options::gpt5DefaultOptions("gpt-5.2", std::nullopt) ==
          std::optional<Json>(Json{{"reasoningEffort", "medium"}, {"reasoningSummary", "auto"}}));
  REQUIRE(openai_options::gpt5DefaultOptions("GPT-5-mini", std::nullopt).has_value());
  REQUIRE_FALSE(openai_options::gpt5DefaultOptions("gpt-5-chat-latest", std::nullopt).has_value());
  REQUIRE_FALSE(openai_options::gpt5DefaultOptions("gpt-5-pro", std::nullopt).has_value());
  REQUIRE_FALSE(openai_options::gpt5DefaultOptions("gpt-4o", std::nullopt).has_value());
  ais::Capabilities unsupported;
  unsupported.reasoning = ais::Capabilities::Reasoning{};
  unsupported.reasoning->supported = false;
  REQUIRE_FALSE(openai_options::gpt5DefaultOptions("gpt-5.2", unsupported).has_value());
}

TEST_CASE("OpenAI default options disable storage and merge GPT-5 reasoning defaults", "[providers][openai-options]") {
  REQUIRE(openai_options::openAIDefaultOptions("gpt-4o", std::nullopt) ==
          std::optional<Json>(Json{{"store", false}}));
  REQUIRE(openai_options::openAIDefaultOptions("gpt-5", std::nullopt) ==
          std::optional<Json>(
              Json{{"store", false}, {"reasoningEffort", "medium"}, {"reasoningSummary", "auto"}}));
}


TEST_CASE("native Chat Completions providers keep their identity and API presets", "[providers][openai-chat]") {
  namespace deepseek = lazycode::ai::providers::deepseek;
  namespace cerebras = lazycode::ai::providers::cerebras;
  namespace togetherai = lazycode::ai::providers::togetherai;

  Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  const auto deep = deepseek::model("deepseek-chat", settings);
  REQUIRE(deep);
  REQUIRE(deep.value().provider == "deepseek");
  REQUIRE(deep.value().language->api.name == "chat-completions");
  REQUIRE(deep.value().language->api.host.metadataKey == std::optional<std::string>("deepseek"));
  REQUIRE(api::baseURL(deep.value().language->api.host.baseURL, "deepseek-chat") ==
          std::optional<std::string>("https://api.deepseek.com/v1"));
  REQUIRE(deep.value().language->compatibility->maxTokensField ==
          std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
              lazycode::schema::model_compatibility::MaxTokensField::max_tokens));

  const auto cbs = cerebras::model("qwen-3", settings);
  REQUIRE(cbs);
  REQUIRE(cbs.value().provider == "cerebras");
  REQUIRE(api::baseURL(cbs.value().language->api.host.baseURL, "qwen-3") ==
          std::optional<std::string>("https://api.cerebras.ai/v1"));
  REQUIRE(cbs.value().language->compatibility->maxTokensField ==
          std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
              lazycode::schema::model_compatibility::MaxTokensField::max_tokens));
  REQUIRE(cbs.value().language->compatibility->reasoningField == std::optional<std::string>("reasoning"));
  const auto &cache = std::get<ais::Capabilities::Cache>(*cbs.value().language->capabilities->cache);
  REQUIRE(cache.affinity == std::optional<bool>(true));

  const auto together = togetherai::model("llama", settings);
  REQUIRE(together);
  REQUIRE(together.value().provider == "togetherai");
  REQUIRE(api::baseURL(together.value().language->api.host.baseURL, "llama") ==
          std::optional<std::string>("https://api.together.xyz/v1"));
  REQUIRE(together.value().language->compatibility->maxTokensField ==
          std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
              lazycode::schema::model_compatibility::MaxTokensField::max_tokens));
  REQUIRE(together.value().language->capabilities->tools->strict == std::optional<bool>(false));
  const auto env = togetherai::togetherai();
  REQUIRE(env);
  const auto envModel = env.value().language("llama");
  REQUIRE(envModel);
  REQUIRE(envModel.value().auth.vars ==
          std::vector<std::string>{"TOGETHER_API_KEY", "TOGETHER_AI_API_KEY"});

  Settings custom = settings;
  custom.baseURL = "https://gateway.example/v1";
  const auto customDeep = deepseek::model("deepseek-chat", custom);
  REQUIRE(customDeep);
  REQUIRE(api::baseURL(customDeep.value().language->api.host.baseURL, "deepseek-chat") ==
          std::optional<std::string>("https://gateway.example/v1"));
}


TEST_CASE("Fireworks exposes native Chat Completions and Embeddings endpoints", "[providers][fireworks]") {
  namespace fireworks = lazycode::ai::providers::fireworks;
  Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  settings.headers = std::map<std::string, std::string>{{"x-application", "opencode"}};
  settings.body = Json{{"service_tier", "priority"}};
  settings.extra = Json{{"reasoningEffort", "high"}};

  const auto chat = fireworks::model("model", settings);
  REQUIRE(chat);
  REQUIRE(chat.value().provider == "fireworks");
  REQUIRE(chat.value().language->api.name == "chat-completions");
  REQUIRE(chat.value().language->api.wire->protocol.id == "openai-chat");
  REQUIRE(chat.value().language->api.host.metadataKey == std::optional<std::string>("fireworks"));
  REQUIRE(api::baseURL(chat.value().language->api.host.baseURL, "model") ==
          std::optional<std::string>("https://api.fireworks.ai/inference/v1"));
  const auto &cache = std::get<ais::Capabilities::Cache>(*chat.value().language->capabilities->cache);
  REQUIRE(cache.affinity == std::optional<bool>(true));
  REQUIRE(chat.value().language->options->http->headers ==
          std::optional<std::map<std::string, std::string>>(settings.headers));
  REQUIRE(chat.value().language->options->http->body == std::optional<Json>(*settings.body));
  REQUIRE(chat.value().language->options->native == std::optional<Json>(Json{{"reasoningEffort", "high"}}));

  Settings custom = settings;
  custom.baseURL = "https://gateway.example/v1";
  const auto customChat = fireworks::model("model", custom);
  REQUIRE(customChat);
  REQUIRE(api::baseURL(customChat.value().language->api.host.baseURL, "model") ==
          std::optional<std::string>("https://gateway.example/v1"));

  Settings env;
  const auto embedding = fireworks::embeddingsModel("nomic-ai/nomic-embed-text-v1.5", env);
  REQUIRE(embedding);
  REQUIRE(embedding.value().provider == "fireworks");
  REQUIRE(embedding.value().kind == api::Kind::embedding);
  REQUIRE(embedding.value().deployment.has_value());
  const auto &deploymentApi = std::get<api::EmbeddingApi>(embedding.value().deployment->api);
  REQUIRE(deploymentApi.name == "openai-embeddings");
  REQUIRE(deploymentApi.host.metadataKey == std::optional<std::string>("fireworks"));
  REQUIRE(api::baseURL(deploymentApi.host.baseURL, "nomic-ai/nomic-embed-text-v1.5") ==
          std::optional<std::string>("https://api.fireworks.ai/inference/v1"));
  REQUIRE(embedding.value().auth.vars == std::vector<std::string>{"FIREWORKS_API_KEY"});
}


TEST_CASE("Groq extends Chat Completions with parsed reasoning and its own options", "[providers][groq]") {
  namespace groq = lazycode::ai::providers::groq;
  Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  const auto built = groq::model("llama-3.3-70b-versatile", settings);
  REQUIRE(built);
  REQUIRE(built.value().provider == "groq");
  REQUIRE(built.value().language->api.name == "chat-completions");
  REQUIRE(built.value().language->api.wire->protocol.id == "groq-chat");
  REQUIRE(api::baseURL(built.value().language->api.host.baseURL, "llama-3.3-70b-versatile") ==
          std::optional<std::string>("https://api.groq.com/openai/v1"));
  REQUIRE(built.value().language->compatibility->maxTokensField ==
          std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
              lazycode::schema::model_compatibility::MaxTokensField::max_completion_tokens));
  REQUIRE(built.value().language->compatibility->reasoningField == std::optional<std::string>("reasoning"));
  REQUIRE(built.value().language->compatibility->requireReasoning == std::optional<bool>(false));
  REQUIRE(built.value().language->capabilities->tools->strict == std::optional<bool>(false));

  lazycode::ai::text::RequestInput input;
  input.model = built.value();
  input.prompt = Json("Hello");
  input.native = Json{{"user", "test-user"}, {"includeReasoning", true}};
  const auto result =
      runAwaitable(lazycode::ai::route::client::compileRequest(lazycode::ai::text::request(input)));
  REQUIRE(result);
  REQUIRE(result.value().body.has_value());
  REQUIRE((*result.value().body)["reasoning_format"] == "parsed");
  REQUIRE((*result.value().body)["user"] == "test-user");
  REQUIRE_FALSE(result.value().body->contains("include_reasoning"));

  const auto gpt = groq::model("openai/gpt-oss-20b", settings);
  REQUIRE(gpt);
  lazycode::ai::text::RequestInput ossInput;
  ossInput.model = gpt.value();
  ossInput.prompt = Json("Hello");
  ossInput.native = Json{{"includeReasoning", false}};
  const auto ossCompiled = runAwaitable(
      lazycode::ai::route::client::compileRequest(lazycode::ai::text::request(ossInput)));
  REQUIRE(ossCompiled);
  REQUIRE_FALSE(ossCompiled.value().body->contains("reasoning_format"));
  REQUIRE((*ossCompiled.value().body)["include_reasoning"] == false);

  lazycode::ai::text::RequestInput badInput;
  badInput.model = built.value();
  badInput.prompt = Json("Hello");
  badInput.native = Json{{"includeReasoning", "false"}};
  const auto bad = runAwaitable(
      lazycode::ai::route::client::compileRequest(lazycode::ai::text::request(badInput)));
  REQUIRE_FALSE(bad.hasValue());
  REQUIRE(ais::tag(bad.error().reason) == "InvalidRequest");
}
