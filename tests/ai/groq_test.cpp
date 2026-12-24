#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/providers/groq.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/client.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/text.hpp"
#include "ai/tool.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace groq = lazycode::ai::providers::groq;
namespace openai_chat = lazycode::ai::protocols::openai_chat;
namespace provider = lazycode::ai::provider;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace tool = lazycode::ai::tool;

using Json = lazycode::schema::Json;

tool::Tool weatherTool() {
  tool::Config config;
  config.name = "get_weather";
  config.description = "Get current weather for a city.";
  config.input = Json{{"type", "object"},
                      {"properties", Json{{"city", Json{{"type", "string"}}}}},
                      {"required", Json::array({"city"})},
                      {"additionalProperties", false}};
  return tool::build(config);
}

lazycode::Result<client::CompiledRequest, schema::AIError> compileInput(const text::RequestInput &input) {
  return runAwaitable(client::compileRequest(text::request(input)));
}

provider::Settings fixtureSettings() {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  return settings;
}

schema::Message reasoningAssistant() {
  schema::AssistantMessage assistant;
  assistant.content.push_back(schema::ReasoningPart{.text = "Thinking"});
  assistant.content.push_back(schema::TextPart{.text = "Answer"});
  return assistant;
}

}  // namespace

TEST_CASE("Groq reuses Chat streaming and defaults to parsed reasoning", "[groq]") {
  const auto built = groq::model("llama-3.3-70b-versatile", fixtureSettings());
  REQUIRE(built);
  const auto &model = built.value();
  REQUIRE(model.provider == "groq");
  REQUIRE(model.language->api.wire->protocol.id == "groq-chat");
  REQUIRE(api::baseURL(model.language->api.host.baseURL, model.id) ==
          std::optional<std::string>("https://api.groq.com/openai/v1"));

  text::RequestInput input;
  input.model = model;
  input.prompt = Json("Hello");
  input.tools = std::vector<text::ToolInput>{weatherTool()};
  input.maxTokens = 64;
  const auto compiled = compileInput(input);
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  const Json &body = *compiled.value().body;
  REQUIRE(body["max_completion_tokens"] == 64);
  REQUIRE(body["stream_options"] == Json{{"include_usage", true}});
  REQUIRE(body["reasoning_format"] == "parsed");
  for (const char *key : {"store", "max_tokens", "include_reasoning", "parallel_tool_calls", "service_tier", "user"})
    REQUIRE_FALSE(body.contains(key));
  REQUIRE_FALSE(body["tools"][0]["function"].contains("strict"));
}

TEST_CASE("Groq lowers its own options for custom catalog identities and endpoints", "[groq]") {
  provider::Settings settings = fixtureSettings();
  settings.baseURL = "https://gateway.example/v1";
  settings.headers = std::map<std::string, std::string>{{"x-client", "test"}};
  settings.body = Json{{"custom", "value"}};
  settings.extra = Json{{"reasoningEffort", "default"},
                        {"parallelToolCalls", true},
                        {"serviceTier", "flex"},
                        {"user", "test-user"}};
  const auto built = groq::model("qwen/qwen3.6-27b", settings);
  REQUIRE(built);
  auto model = built.value();
  model.provider = "custom-groq";
  REQUIRE(api::baseURL(model.language->api.host.baseURL, model.id) ==
          std::optional<std::string>("https://gateway.example/v1"));
  REQUIRE(model.language->options.has_value());
  REQUIRE(model.language->options->http.has_value());
  REQUIRE(model.language->options->http->headers ==
          std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"x-client", "test"}}));
  REQUIRE(model.language->options->http->body == std::optional<Json>(Json{{"custom", "value"}}));

  text::RequestInput input;
  input.model = model;
  input.prompt = Json("Hello");
  input.tools = std::vector<text::ToolInput>{weatherTool()};
  input.native = Json{{"parallelToolCalls", false}, {"includeReasoning", false}};
  const auto compiled = compileInput(input);
  REQUIRE(compiled);
  const Json &body = *compiled.value().body;
  REQUIRE(body["reasoning_effort"] == "default");
  REQUIRE(body["reasoning_format"] == "parsed");
  REQUIRE(body["parallel_tool_calls"] == false);
  REQUIRE(body["service_tier"] == "flex");
  REQUIRE(body["user"] == "test-user");
  REQUIRE_FALSE(body.contains("include_reasoning"));
  for (const char *key : {"reasoningFormat", "reasoningEffort", "parallelToolCalls", "serviceTier"})
    REQUIRE_FALSE(body.contains(key));
}

TEST_CASE("Groq honors disableParallelToolUse and sends parallel_tool_calls only with tools", "[groq]") {
  const auto built = groq::model("openai/gpt-oss-20b", fixtureSettings());
  REQUIRE(built);

  text::RequestInput withToolsInput;
  withToolsInput.model = built.value();
  withToolsInput.prompt = Json("Hello");
  withToolsInput.tools = std::vector<text::ToolInput>{weatherTool()};
  schema::ToolChoice choice;
  choice.type = "auto";
  choice.disableParallelToolUse = true;
  withToolsInput.toolChoice = choice;
  const auto withTools = compileInput(withToolsInput);
  REQUIRE(withTools);
  REQUIRE((*withTools.value().body)["parallel_tool_calls"] == false);

  text::RequestInput withoutToolsInput;
  withoutToolsInput.model = built.value();
  withoutToolsInput.prompt = Json("Hello");
  withoutToolsInput.native = Json{{"parallelToolCalls", true}};
  const auto withoutTools = compileInput(withoutToolsInput);
  REQUIRE(withoutTools);
  REQUIRE_FALSE(withoutTools.value().body->contains("parallel_tool_calls"));
}

TEST_CASE("Groq replays reasoning only when present and preserves explicit reasoning exclusion", "[groq]") {
  const auto built = groq::model("openai/gpt-oss-20b", fixtureSettings());
  REQUIRE(built);
  text::RequestInput input;
  input.model = built.value();
  input.messages = std::vector<text::MessageInput>{schema::user("Think"), reasoningAssistant(),
                                                   schema::user("Again"), schema::assistant("Answer only"),
                                                   schema::user("Continue")};
  input.native = Json{{"reasoningEffort", "low"}, {"includeReasoning", false}};
  const auto compiled = compileInput(input);
  REQUIRE(compiled);
  const Json &body = *compiled.value().body;
  REQUIRE(body["reasoning_effort"] == "low");
  REQUIRE(body["include_reasoning"] == false);
  REQUIRE_FALSE(body.contains("reasoning_format"));
  REQUIRE(body["messages"][1]["reasoning"] == "Thinking");
  REQUIRE(body["messages"][1]["content"] == "Answer");
  REQUIRE_FALSE(body["messages"][1].contains("reasoning_content"));
  REQUIRE_FALSE(body["messages"][3].contains("reasoning"));
}

TEST_CASE("Groq omits reasoning_format for the GPT-OSS family by default", "[groq]") {
  for (const std::string id : {"openai/gpt-oss-20b", "openai/gpt-oss-120b", "openai/gpt-oss-safeguard-20b"}) {
    const auto built = groq::model(id, fixtureSettings());
    REQUIRE(built);
    text::RequestInput input;
    input.model = built.value();
    input.prompt = Json("Hello");
    const auto compiled = compileInput(input);
    REQUIRE(compiled);
    REQUIRE_FALSE(compiled.value().body->contains("reasoning_format"));
    REQUIRE_FALSE(compiled.value().body->contains("include_reasoning"));
  }
}

TEST_CASE("Groq validates option types", "[groq]") {
  const auto built = groq::model("qwen", fixtureSettings());
  REQUIRE(built);
  text::RequestInput input;
  input.model = built.value();
  input.prompt = Json("Hello");
  input.native = Json{{"includeReasoning", "false"}};
  const auto compiled = compileInput(input);
  REQUIRE_FALSE(compiled.hasValue());
  REQUIRE(schema::tag(compiled.error().reason) == "InvalidRequest");
}
