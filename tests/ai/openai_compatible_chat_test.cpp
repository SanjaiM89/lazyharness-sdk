#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace auth_source = lazycode::ai::auth_source;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
namespace openai = lazycode::ai::protocols::openai_chat;
namespace route_auth = lazycode::ai::route::auth;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;
using ResponseResult = lazycode::Result<executor::HttpResponse, schema::AIError>;
using GenerateResult = lazycode::Result<schema::TextResponse, schema::AIError>;

struct SseText {
  std::string value;
};

std::string sseEvents(std::initializer_list<std::variant<Json, SseText>> chunks) {
  std::string out;
  for (const auto &chunk : chunks) {
    if (const auto *value = std::get_if<Json>(&chunk))
      out += "data: " + value->dump() + "\n\n";
    else
      out += "data: " + std::get<SseText>(chunk).value + "\n\n";
  }
  out += "data: [DONE]\n\n";
  return out;
}

Json deltaChunk(const Json &delta, std::optional<std::string> finishReason = std::nullopt) {
  Json choice{{"delta", delta}, {"finish_reason", finishReason ? Json(*finishReason) : Json(nullptr)}};
  return Json{{"id", "chatcmpl_fixture"}, {"choices", Json::array({choice})}, {"usage", nullptr}};
}

Json usageChunk(const Json &usage) {
  return Json{{"id", "chatcmpl_fixture"}, {"choices", Json::array()}, {"usage", usage}};
}

executor::Execute fixedSse(std::string body) {
  return [body = std::move(body)](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return ResponseResult::ok(std::move(response));
  };
}

model::Model languageModel(std::string id, std::string provider, std::optional<std::string> baseURL = std::nullopt,
                           std::optional<schema::Capabilities> capabilities = std::nullopt,
                           std::optional<schema::LanguageModelCompatibility> compatibility = std::nullopt) {
  api::LanguageApi value = openai::api();
  if (baseURL) value.host.baseURL = api::BaseURL(*baseURL);
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(id);
  out.provider = std::move(provider);
  out.language = model::LanguageFields{
      .api = std::move(value), .capabilities = capabilities, .compatibility = compatibility};
  out.auth = auth_source::sourceOf(out.language->api.auth);
  return out;
}

model::Model fixtureModel() {
  auto out = languageModel("deepseek-chat", "deepseek", std::string("https://api.deepseek.test/v1/"));
  out.language->api.query = api::StringRecord{{"api-version", "2026-01-01"}};
  out.language->api.auth = route_auth::Authentication(route_auth::bearer("test-key"));
  out.language->api.host.metadataKey = "deepseek";
  out.auth = auth_source::sourceOf(out.language->api.auth);
  return out;
}

model::Model copilotModel() {
  auto out = languageModel("gemini-3-pro", "github-copilot", std::string("https://api.githubcopilot.test"));
  out.language->api.host.metadataKey = "github-copilot";
  return out;
}

text::RequestInput baseRequest(const model::Model &value) {
  text::RequestInput out;
  out.model = value;
  out.prompt = Json("Say hello.");
  out.maxTokens = 20;
  out.temperature = 0;
  return out;
}

text::RequestInput fixtureRequest() {
  auto out = baseRequest(fixtureModel());
  out.system = Json("You are concise.");
  return out;
}

text::RequestInput copilotRequest() {
  auto out = baseRequest(copilotModel());
  out.prompt = Json("Read the project.");
  out.maxTokens.reset();
  out.temperature.reset();
  return out;
}

client::CompiledRequest compileOk(const text::RequestInput &input) {
  auto compiled = runAwaitable(client::compileRequest(text::request(input)));
  REQUIRE(compiled);
  return compiled.value();
}

Json compileBody(const text::RequestInput &input) {
  auto compiled = compileOk(input);
  REQUIRE(compiled.body.has_value());
  return *compiled.body;
}

schema::ToolDefinition toolDefinition(const std::string &name, const Json &inputSchema,
                                      const std::string &description = "Lookup data") {
  schema::ToolDefinition out;
  out.name = name;
  out.description = description;
  out.inputSchema = inputSchema;
  return out;
}

schema::ToolResultValue contentResult(const Json &value = Json::array()) {
  return schema::makeToolResultValue(Json{{"type", "content"}, {"value", value}});
}

schema::ToolResultValue defaultResult(const Json &value) { return schema::defaultToolResultValue(value); }

text::MessageInput assistantToolCall(const std::string &id, const std::string &name, const Json &input) {
  return text::MessageInput(schema::makeAssistant(
      Json::array({lazycode::schema::encode(schema::ToolCallPart{.id = id, .name = name, .input = input})})));
}

text::MessageInput toolResult(const std::string &id, const std::string &name, const schema::ToolResultValue &result) {
  return text::MessageInput(schema::makeTool({schema::ToolResultPart{.id = id, .name = name, .result = result}}));
}

bool matchesJson(const Json &actual, const Json &expected) {
  if (expected.is_object()) {
    if (!actual.is_object()) return false;
    for (const auto &[key, value] : expected.items()) {
      if (!actual.contains(key)) return false;
      if (!matchesJson(actual.at(key), value)) return false;
    }
    return true;
  }
  if (expected.is_array()) {
    if (!actual.is_array() || actual.size() != expected.size()) return false;
    for (std::size_t index = 0; index < expected.size(); ++index)
      if (!matchesJson(actual.at(index), expected.at(index))) return false;
    return true;
  }
  return actual == expected;
}

void requireMatches(const Json &actual, const Json &expected) {
  INFO("actual: " << actual.dump() << "\nexpected: " << expected.dump());
  REQUIRE(matchesJson(actual, expected));
}

struct TestResponse {
  schema::AssistantMessage message;
  std::optional<schema::Usage> usage;
  schema::FinishDetails finish;
  std::vector<schema::StreamEvent> events;
  std::string text;
  std::string reasoning;
  std::vector<schema::ToolCall> toolCalls;
};

using TestResponseResult = lazycode::Result<TestResponse, schema::AIError>;

asio::awaitable<TestResponseResult> generateResponse(const text::RequestInput &input, executor::Execute execute) {
  auto service = client::textOperations(executor::Interface{std::move(execute)});
  auto stream = service.stream(text::request(input), {});
  std::vector<schema::StreamEvent> events;
  while (true) {
    auto item = co_await stream.next();
    if (!item) co_return TestResponseResult::err(std::move(item).error());
    if (!item->has_value()) break;
    events.push_back(std::move(**item));
  }
  schema::ResponseState state = schema::ResponseFold::empty();
  for (const auto &event : events) schema::ResponseFold::reduce(state, event);
  auto completed = schema::ResponseFold::complete(state);
  if (!completed) {
    schema::InvalidOutput reason;
    reason.message = "The stream ended without a finish event";
    co_return TestResponseResult::err(schema::AIError{reason, std::nullopt});
  }
  TestResponse out;
  out.message = completed->message;
  out.usage = completed->usage;
  out.finish = completed->finish;
  out.text = schema::text(schema::Message(out.message));
  out.reasoning = schema::reasoning(out.message);
  for (const auto &event : events)
    if (const auto *call = std::get_if<schema::ToolCall>(&event)) out.toolCalls.push_back(*call);
  out.events = std::move(events);
  co_return TestResponseResult::ok(std::move(out));
}

TestResponse okResponse(TestResponseResult result) {
  REQUIRE(result);
  return std::move(result).value();
}

GenerateResult runGenerate(const text::RequestInput &input, executor::Execute execute) {
  auto service = client::textOperations(executor::Interface{std::move(execute)});
  return runAwaitable(runtime::generate(service, text::request(input)));
}

std::vector<schema::ReasoningEnd> reasoningEnds(const std::vector<schema::StreamEvent> &events) {
  std::vector<schema::ReasoningEnd> out;
  for (const auto &event : events)
    if (const auto *value = std::get_if<schema::ReasoningEnd>(&event)) out.push_back(*value);
  return out;
}

std::string eventType(const schema::StreamEvent &event) { return std::string(schema::tag(event)); }

}  // namespace

TEST_CASE("serializes user and tool video for unknown compatible providers", "[openai-compatible-chat]") {
  const std::string inlineVideo = "data:video/mp4;base64,AAEC";
  const std::string url = "https://example.com/clip.mp4";
  auto inlineAsset = media::fromDataUrl(inlineVideo);
  REQUIRE(inlineAsset);

  text::RequestInput input;
  input.model = languageModel("video-model", "custom", std::string("https://api.custom.test/v1"));
  input.messages = {
      text::MessageInput(schema::makeUser(Json::array(
          {lazycode::schema::encode(schema::MediaPart{.media = inlineAsset.value()}),
           lazycode::schema::encode(schema::MediaPart{.media = media::url(url, std::string("video/mp4"))})}))),
      assistantToolCall("call_video", "read", Json::object()),
      toolResult("call_video", "read",
                 schema::makeToolResultValue(Json{
                     {"type", "content"},
                     {"value", Json::array({Json{{"type", "file"}, {"uri", url}, {"mime", "video/mp4"}}})}})),
  };

  const Json body = compileBody(input);
  REQUIRE(body["messages"][0] == Json{
                                       {"role", "user"},
                                       {"content", Json::array({
                                                       Json{{"type", "video_url"}, {"video_url", {{"url", inlineVideo}}}},
                                                       Json{{"type", "video_url"}, {"video_url", {{"url", url}}}},
                                                   })}});
  REQUIRE(body["messages"].size() == 4);
  REQUIRE(body["messages"][2] == Json{{"role", "tool"}, {"tool_call_id", "call_video"}, {"content", ""}});
  REQUIRE(body["messages"][3] ==
          Json{{"role", "user"},
               {"content", Json::array({Json{{"type", "video_url"}, {"video_url", {{"url", url}}}}})}});
}

TEST_CASE("prepares generic Chat target", "[openai-compatible-chat]") {
  auto input = fixtureRequest();
  input.tools.push_back(toolDefinition("lookup", Json{{"type", "object"}}));
  input.toolChoice = schema::ToolChoice{.type = "required"};

  const auto prepared = compileOk(input);
  REQUIRE(prepared.api == "chat-completions");
  REQUIRE(prepared.model.id == "deepseek-chat");
  REQUIRE(prepared.model.provider == "deepseek");
  REQUIRE(prepared.model.language.has_value());
  REQUIRE(prepared.model.language->api.name == "chat-completions");
  REQUIRE(api::baseURL(prepared.model.language->api.host.baseURL, prepared.model.id) ==
          std::optional<std::string>("https://api.deepseek.test/v1/"));
  REQUIRE(prepared.model.language->api.query ==
          std::optional<api::StringRecord>(api::StringRecord{{"api-version", "2026-01-01"}}));
  REQUIRE(prepared.body.has_value());
  requireMatches(*prepared.body, Json::parse(R"({
    "model": "deepseek-chat",
    "messages": [
      {"role": "system", "content": "You are concise."},
      {"role": "user", "content": "Say hello."}
    ],
    "tools": [
      {
        "type": "function",
        "function": {"name": "lookup", "description": "Lookup data", "parameters": {"type": "object"}, "strict": false}
      }
    ],
    "tool_choice": "required",
    "stream": true,
    "stream_options": {"include_usage": true},
    "max_tokens": 20,
    "temperature": 0
  })"));
}

TEST_CASE("matches AI SDK compatible basic request body fixture", "[openai-compatible-chat]") {
  const Json body = compileBody(fixtureRequest());
  requireMatches(body, Json::parse(R"({
    "model": "deepseek-chat",
    "messages": [
      {"role": "system", "content": "You are concise."},
      {"role": "user", "content": "Say hello."}
    ],
    "stream": true,
    "stream_options": {"include_usage": true},
    "max_tokens": 20,
    "temperature": 0
  })"));
}

TEST_CASE("places cache breakpoints only when the model declares cache markers", "[openai-compatible-chat]") {
  const auto prepare = [](std::optional<std::string> cacheFormat) -> Json {
    std::optional<schema::Capabilities> capabilities;
    if (cacheFormat) {
      schema::Capabilities caps;
      schema::Capabilities::Cache cache;
      schema::Capabilities::CacheExplicit explicitCache;
      explicitCache.targets = *cacheFormat == "alibaba"
                                  ? std::vector<std::string>{"system", "messages"}
                                  : std::vector<std::string>{"tools", "system", "messages"};
      cache.explicit_ = std::variant<bool, schema::Capabilities::CacheExplicit>(explicitCache);
      caps.cache = std::variant<bool, schema::Capabilities::Cache>(cache);
      capabilities = caps;
    }
    auto selected = languageModel("claude-sonnet-5", "custom", std::string("https://api.custom.test/v1"),
                                  capabilities);
    text::RequestInput input;
    input.model = selected;
    input.system = Json("You are concise.");
    input.prompt = Json("Say hello.");
    input.tools.push_back(toolDefinition("lookup", Json::object()));
    return compileBody(input);
  };

  const Json declared = prepare("anthropic");
  requireMatches(declared, Json::parse(R"({
    "messages": [
      {"role": "system", "content": [{"type": "text", "text": "You are concise.", "cache_control": {"type": "ephemeral"}}]},
      {"role": "user", "content": [{"type": "text", "text": "Say hello.", "cache_control": {"type": "ephemeral"}}]}
    ],
    "tools": [{"function": {"name": "lookup"}, "cache_control": {"type": "ephemeral"}}]
  })"));
  REQUIRE(declared.dump().find("\"ttl\"") == std::string::npos);

  const Json alibaba = prepare("alibaba");
  requireMatches(alibaba, Json::parse(R"({
    "messages": [
      {"role": "system", "content": [{"type": "text", "text": "You are concise.", "cache_control": {"type": "ephemeral"}}]},
      {"role": "user", "content": [{"type": "text", "text": "Say hello.", "cache_control": {"type": "ephemeral"}}]}
    ]
  })"));
  REQUIRE_FALSE(alibaba["tools"][0].contains("cache_control"));

  REQUIRE(prepare(std::nullopt).dump().find("cache_control") == std::string::npos);
}

TEST_CASE("configures the max tokens request field", "[openai-compatible-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.maxTokensField = lazycode::schema::model_compatibility::MaxTokensField::max_completion_tokens;
  auto compatible = languageModel("custom-model", "custom", std::string("https://api.custom.test/v1"), std::nullopt,
                                  compatibility);
  text::RequestInput input;
  input.model = compatible;
  input.prompt = Json("Say hello.");
  input.maxTokens = 20;
  const Json body = compileBody(input);
  requireMatches(body, Json{{"max_completion_tokens", 20}});
  REQUIRE_FALSE(body.contains("max_tokens"));
}

TEST_CASE("enables ZAI tool streaming except for GLM 4.5 models", "[openai-compatible-chat]") {
  const auto prepare = [](const std::string &provider, const std::string &baseURL, const std::string &id) -> Json {
    auto selected = languageModel(id, provider, baseURL);
    text::RequestInput input;
    input.model = selected;
    input.prompt = Json("Use a tool.");
    input.tools.push_back(toolDefinition("lookup", Json::object()));
    return compileBody(input);
  };

  const Json current = prepare("zai", "https://api.z.ai/api/paas/v4", "glm-4.7");
  requireMatches(current, Json{{"tool_stream", true}});

  for (const char *id : {"glm-4.5", "glm-4.5-air", "glm-4.5-flash", "glm-4.5v"}) {
    const Json legacy = prepare("zhipuai", "https://open.bigmodel.cn/api/paas/v4", id);
    REQUIRE_FALSE(legacy.contains("tool_stream"));
  }
}

TEST_CASE("matches AI SDK compatible tool request body fixture", "[openai-compatible-chat]") {
  text::RequestInput input;
  input.model = fixtureModel();
  input.tools.push_back(toolDefinition(
      "lookup",
      Json::parse(
          R"({"type": "object", "properties": {"query": {"type": "string"}}, "required": ["query"]})")));
  input.toolChoice = schema::ToolChoice{.type = "tool", .name = std::string("lookup")};
  input.messages = {
      text::MessageInput(schema::user("What is the weather?")),
      assistantToolCall("call_1", "lookup", Json{{"query", "weather"}}),
      toolResult("call_1", "lookup", defaultResult(Json{{"forecast", "sunny"}})),
  };

  const Json body = compileBody(input);
  requireMatches(body, Json::parse(R"({
    "model": "deepseek-chat",
    "messages": [
      {"role": "user", "content": "What is the weather?"},
      {
        "role": "assistant",
        "content": null,
        "tool_calls": [
          {
            "id": "call_1",
            "type": "function",
            "function": {"name": "lookup", "arguments": "{\"query\":\"weather\"}"}
          }
        ]
      },
      {"role": "tool", "tool_call_id": "call_1", "content": "{\"forecast\":\"sunny\"}"}
    ],
    "tools": [
      {
        "type": "function",
        "function": {
          "name": "lookup",
          "description": "Lookup data",
          "parameters": {"type": "object", "properties": {"query": {"type": "string"}}, "required": ["query"]},
          "strict": false
        }
      }
    ],
    "tool_choice": {"type": "function", "function": {"name": "lookup"}},
    "stream": true,
    "stream_options": {"include_usage": true}
  })"));
}

TEST_CASE("normalizes tool call IDs for the selected model family", "[openai-compatible-chat]") {
  struct Case {
    std::string provider;
    std::string modelID;
    std::string id;
    std::string expected;
  };
  const std::string longID = "call_" + std::string(48, 'a');
  const std::vector<Case> cases = {
      {"custom", "mistral-small", "toolu_01CBhTTz95qkd9LJMdC9sf8t", "toolu01CB"},
      {"custom", "devstral-small", "abc", "abc000000"},
      {"custom", "codestral-latest", "toolu_01CBhTTz95", "toolu01CB"},
      {"custom", "pixtral-large", "toolu_01CBhTTz95", "toolu01CB"},
      {"custom", "open-mixtral-8x22b", "toolu_01CBhTTz95", "toolu01CB"},
      {"gateway", "anthropic/claude-sonnet-4", "call|item/+", "call_item__"},
      {"gateway", "openai/gpt-4o", longID, longID.substr(0, 40)},
      {"custom", "ordinary-model", "call|item/+", "call|item/+"},
      {"mistral", "zai-glm-5-2", "call_long_identifier", "call_long_identifier"},
  };

  for (const auto &item : cases) {
    auto selected =
        languageModel(item.modelID, item.provider, std::string("https://api.custom.test/v1"));
    text::RequestInput input;
    input.model = selected;
    input.messages = {assistantToolCall(item.id, "lookup", Json::object()),
                      toolResult(item.id, "lookup", contentResult())};
    const Json body = compileBody(input);
    requireMatches(body["messages"],
                   Json::array({
                       Json{{"role", "assistant"},
                            {"tool_calls", Json::array({Json{{"id", item.expected}}})}},
                       Json{{"role", "tool"}, {"tool_call_id", item.expected}},
                   }));
  }
}

TEST_CASE("bridges tool results for Mistral-family models and honors compatibility overrides",
          "[openai-compatible-chat]") {
  struct Case {
    std::string id;
    std::optional<bool> override;
    bool bridge;
  };
  const std::vector<Case> cases = {
      {"mistral-small", std::nullopt, true},   {"devstral-small", std::nullopt, true},
      {"codestral-latest", std::nullopt, true}, {"pixtral-large", std::nullopt, true},
      {"open-mixtral-8x22b", std::nullopt, true}, {"ordinary-model", std::nullopt, false},
      {"ordinary-model", true, true},          {"mistral-small", false, false},
  };

  for (const auto &item : cases) {
    std::optional<schema::LanguageModelCompatibility> compatibility;
    if (item.override) {
      schema::LanguageModelCompatibility value;
      value.requireAssistantAfterTool = *item.override;
      compatibility = value;
    }
    auto selected = languageModel(item.id, "custom", std::string("https://api.custom.test/v1"), std::nullopt,
                                  compatibility);
    text::RequestInput input;
    input.model = selected;
    input.messages = {
        assistantToolCall("call_1", "lookup", Json::object()),
        toolResult("call_1", "lookup", defaultResult(Json("Sunny"))),
        text::MessageInput(schema::user("What next?")),
    };
    const Json body = compileBody(input);
    std::vector<std::string> roles;
    for (const auto &message : body["messages"]) roles.push_back(message["role"].get<std::string>());
    const std::vector<std::string> expected =
        item.bridge ? std::vector<std::string>{"assistant", "tool", "assistant", "user"}
                    : std::vector<std::string>{"assistant", "tool", "user"};
    REQUIRE(roles == expected);
    if (item.bridge)
      REQUIRE(body["messages"][2] == Json{{"role", "assistant"}, {"content", "Done."}});
  }
}

TEST_CASE("requires reasoning for DeepSeek models, providers, and endpoints unless explicitly overridden",
          "[openai-compatible-chat]") {
  struct Case {
    std::string id;
    std::string provider;
    std::string baseURL;
    bool required;
    std::optional<std::string> field;
    std::optional<schema::LanguageModelCompatibility> compatibility;
  };
  schema::LanguageModelCompatibility customReasoning;
  customReasoning.requireReasoning = true;
  customReasoning.reasoningField = std::string("reasoning");
  schema::LanguageModelCompatibility disableReasoning;
  disableReasoning.requireReasoning = false;

  const std::vector<Case> cases = {
      {"DeepSeek-V3", "custom", "https://api.custom.test/v1", true, std::nullopt, std::nullopt},
      {"custom-model", "deepseek", "https://api.custom.test/v1", true, std::nullopt, std::nullopt},
      {"custom-model", "custom", "https://API.DeepSeek.COM/v1", true, std::nullopt, std::nullopt},
      {"ordinary-model", "custom", "https://api.custom.test/v1", false, std::nullopt, std::nullopt},
      {"ordinary-model", "custom", "https://api.custom.test/v1", true, std::string("reasoning"), customReasoning},
      {"deepseek-chat", "deepseek", "https://api.deepseek.com/v1", false, std::nullopt, disableReasoning},
  };

  for (const auto &item : cases) {
    auto selected = languageModel(item.id, item.provider, item.baseURL, std::nullopt, item.compatibility);
    text::RequestInput input;
    input.model = selected;
    input.messages = {
        text::MessageInput(schema::assistant("Hello")),
        assistantToolCall("call_1", "lookup", Json::object()),
        toolResult("call_1", "lookup", defaultResult(Json("Sunny"))),
    };
    const Json body = compileBody(input);
    const std::string field = item.field.value_or("reasoning_content");
    for (const auto &message : body["messages"]) {
      if (message["role"] != Json("assistant")) continue;
      if (item.required) {
        REQUIRE(message.contains(field));
        REQUIRE(message[field] == Json(""));
      } else {
        REQUIRE_FALSE(message.contains(field));
      }
    }
  }
}

TEST_CASE("posts to the configured compatible endpoint and parses text usage", "[openai-compatible-chat]") {
  std::optional<std::string> seenUrl;
  std::optional<std::string> seenAuth;
  Json seenBody;

  executor::Execute dynamicResponse = [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seenUrl = request.url;
    if (auto it = request.headers.find("authorization"); it != request.headers.end()) seenAuth = it->second;
    REQUIRE(request.body.has_value());
    seenBody = Json::parse(*request.body);
    const std::string body = sseEvents({
        deltaChunk(Json{{"role", "assistant"}, {"content", "Hello"}}),
        deltaChunk(Json{{"content", "!"}}),
        deltaChunk(Json::object(), std::string("stop")),
        usageChunk(Json::parse(R"({"prompt_tokens": 5, "completion_tokens": 2, "total_tokens": 7})")),
    });
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return ResponseResult::ok(std::move(response));
  };

  const TestResponse response = okResponse(runAwaitable(generateResponse(fixtureRequest(), dynamicResponse)));
  REQUIRE(seenUrl == std::optional<std::string>(
                        "https://api.deepseek.test/v1/chat/completions?api-version=2026-01-01"));
  REQUIRE(seenAuth == std::optional<std::string>("Bearer test-key"));
  requireMatches(seenBody, Json::parse(R"({
    "model": "deepseek-chat",
    "stream": true,
    "messages": [
      {"role": "system", "content": "You are concise."},
      {"role": "user", "content": "Say hello."}
    ]
  })"));

  REQUIRE(response.text == "Hello!");
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->inputTokens == std::optional<double>(5));
  REQUIRE(response.usage->outputTokens == std::optional<double>(2));
  REQUIRE(response.usage->totalTokens == std::optional<double>(7));
  REQUIRE(std::holds_alternative<schema::Finish>(response.events.back()));
  const auto &finish = std::get<schema::Finish>(response.events.back());
  REQUIRE(finish.reason == schema::FinishReason::stop);
  REQUIRE(finish.raw == std::optional<std::string>("stop"));
}

TEST_CASE("ignores events after the done sentinel", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
                               deltaChunk(Json{{"content", "Hello"}}),
                               deltaChunk(Json::object(), std::string("stop")),
                           }) +
                           "data: " + deltaChunk(Json{{"content", " late"}}).dump() + "\n\n";
  const TestResponse response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello");
  REQUIRE(response.finish.reason == schema::FinishReason::stop);
  REQUIRE(response.finish.raw == std::optional<std::string>("stop"));
}

TEST_CASE("ignores bare null frames between deltas", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"}, {"content", "Hello"}}),
      SseText{"null"},
      deltaChunk(Json{{"content", "!"}}),
      SseText{"null"},
      deltaChunk(Json::object(), std::string("stop")),
  });
  const TestResponse response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello!");
  REQUIRE(response.finish.reason == schema::FinishReason::stop);
  REQUIRE(response.finish.raw == std::optional<std::string>("stop"));
}

TEST_CASE("accepts nullable usage and preserves provider fields", "[openai-compatible-chat]") {
  const Json usage = Json::parse(R"({
    "prompt_tokens": null,
    "completion_tokens": null,
    "total_tokens": null,
    "prompt_tokens_details": {"cached_tokens": null, "vendor_cache_tokens": 3},
    "completion_tokens_details": {
      "reasoning_tokens": null,
      "accepted_prediction_tokens": null,
      "rejected_prediction_tokens": null
    },
    "cost": "0.001"
  })");
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), std::string("stop")),
      usageChunk(usage),
  });
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE(result);
  const auto &response = result.value();
  REQUIRE(response.usage.has_value());
  REQUIRE_FALSE(response.usage->inputTokens.has_value());
  REQUIRE_FALSE(response.usage->outputTokens.has_value());
  REQUIRE_FALSE(response.usage->totalTokens.has_value());
  REQUIRE(response.usage->native.has_value());
  requireMatches(*response.usage->native, Json::parse(R"({
    "deepseek": {
      "prompt_tokens": null,
      "completion_tokens": null,
      "total_tokens": null,
      "prompt_tokens_details": {"cached_tokens": null, "vendor_cache_tokens": 3},
      "cost": "0.001"
    }
  })"));
}

TEST_CASE("assembles indexless parallel tool calls across sparse chunks", "[openai-compatible-chat]") {
  auto input = fixtureRequest();
  input.tools.push_back(toolDefinition("weather", Json{{"type", "object"}}, "Get weather"));
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({
                          Json{{"id", "call_paris"},
                               {"function", {{"name", "weather"}, {"arguments", "{\"city\":\""}}}},
                          Json{{"index", nullptr},
                               {"id", "call_london"},
                               {"function", {{"name", "weather"}, {"arguments", "{\"city\":\""}}}},
                      })}}),
      deltaChunk(Json{{"tool_calls", Json::array({
                          Json{{"function", {{"arguments", "London\"}"}}}},
                      })}}),
      deltaChunk(Json{{"tool_calls", Json::array({
                          Json{{"id", "call_paris"},
                               {"function", {{"arguments", "Paris\"}"}}}},
                      })}}),
      deltaChunk(Json::object(), std::string("tool_calls")),
  });
  const TestResponse response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  Json calls = Json::array();
  for (const auto &call : response.toolCalls)
    calls.push_back(Json{{"id", call.id}, {"name", call.name}, {"input", call.input}});
  requireMatches(calls, Json::parse(R"([
    {"id": "call_paris", "name": "weather", "input": {"city": "Paris"}},
    {"id": "call_london", "name": "weather", "input": {"city": "London"}}
  ])"));
}

TEST_CASE("rejects a stream without a required finish reason", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), std::string("")),
  });
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE_FALSE(result);
  const schema::AIError &error = result.error();
  REQUIRE(schema::tag(error.reason) == "Provider");
  const auto &reason = std::get<schema::Provider>(error.reason);
  REQUIRE(reason.problem == schema::ProviderProblem::incomplete_stream);
  REQUIRE(error.message() == "OpenAI Chat stream ended without finish_reason");
}

TEST_CASE("infers stop when finish reasons are optional", "[openai-compatible-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireFinishReason = false;
  auto compatible = languageModel("custom-model", "custom", std::string("https://api.custom.test/v1"), std::nullopt,
                                  compatibility);
  auto input = fixtureRequest();
  input.model = compatible;
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), std::string("")),
  });
  auto result = runGenerate(input, fixedSse(body));
  REQUIRE(result);
  REQUIRE(result.value().finish.reason == schema::FinishReason::stop);
  REQUIRE_FALSE(result.value().finish.raw.has_value());
  REQUIRE_FALSE(result.value().finish.detail.has_value());
}

TEST_CASE("normalizes the end finish reason to stop", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), std::string("end")),
  });
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE(result);
  REQUIRE(result.value().finish.reason == schema::FinishReason::stop);
  REQUIRE(result.value().finish.raw == std::optional<std::string>("end"));
}

TEST_CASE("classifies provider error finish reasons", "[openai-compatible-chat]") {
  {
    const std::string body = sseEvents({deltaChunk(Json::object(), std::string("network_error"))});
    auto result = runGenerate(fixtureRequest(), fixedSse(body));
    REQUIRE_FALSE(result);
    const schema::AIError &error = result.error();
    REQUIRE(schema::tag(error.reason) == "Provider");
    REQUIRE(error.message() == "Provider reported a network error (finish_reason: network_error)");
    const auto &reason = std::get<schema::Provider>(error.reason);
    REQUIRE(reason.body.has_value());
    requireMatches(Json::parse(*reason.body), Json::parse(R"({
      "id": "chatcmpl_fixture",
      "choices": [{"finish_reason": "network_error"}]
    })"));
  }
  {
    const std::string body = sseEvents({deltaChunk(Json::object(), std::string("error"))});
    auto result = runGenerate(fixtureRequest(), fixedSse(body));
    REQUIRE_FALSE(result);
    REQUIRE(schema::tag(result.error().reason) == "Provider");
    REQUIRE(result.error().message() == "Provider reported an error (finish_reason: error)");
  }
  {
    const std::string body = sseEvents({deltaChunk(Json::object(), std::string("future_reason"))});
    auto result = runGenerate(fixtureRequest(), fixedSse(body));
    REQUIRE(result);
    REQUIRE(result.value().finish.reason == schema::FinishReason::unknown);
    REQUIRE(result.value().finish.raw == std::optional<std::string>("future_reason"));
  }
}

TEST_CASE("preserves explicit provider error events", "[openai-compatible-chat]") {
  const Json event = Json::parse(
      R"({"id":"chatcmpl_error","error":{"code":502,"message":"Provider disconnected","details":{"upstream":"vendor"}},"trace_id":"trace_1"})");
  const std::string body = sseEvents({event});
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE_FALSE(result);
  const schema::AIError &error = result.error();
  REQUIRE(schema::tag(error.reason) == "Provider");
  REQUIRE(error.message() == "Provider disconnected");
  const auto &reason = std::get<schema::Provider>(error.reason);
  REQUIRE(reason.body.has_value());
  requireMatches(Json::parse(*reason.body), Json::parse(R"({
    "id": "chatcmpl_error",
    "error": {"code": 502, "message": "Provider disconnected", "details": {"upstream": "vendor"}},
    "trace_id": "trace_1"
  })"));
}

TEST_CASE("maps Z.AI's model_context_window_exceeded finish to a length finish", "[openai-compatible-chat]") {
  const std::string body = sseEvents({deltaChunk(Json::object(), std::string("model_context_window_exceeded"))});
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE(result);
  REQUIRE(result.value().finish.reason == schema::FinishReason::length);
  REQUIRE(result.value().finish.raw == std::optional<std::string>("model_context_window_exceeded"));
}

TEST_CASE("preserves content-filter finishes in the common reason algebra", "[openai-compatible-chat]") {
  const std::string body = sseEvents({deltaChunk(Json::object(), std::string("content_filter"))});
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE(result);
  REQUIRE(result.value().finish.reason == schema::FinishReason::content_filter);
  REQUIRE(result.value().finish.raw == std::optional<std::string>("content_filter"));
}

TEST_CASE("maps Z.AI's sensitive finish to a content-filter finish", "[openai-compatible-chat]") {
  const std::string body = sseEvents({deltaChunk(Json::object(), std::string("sensitive"))});
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE(result);
  REQUIRE(result.value().finish.reason == schema::FinishReason::content_filter);
  REQUIRE(result.value().finish.raw == std::optional<std::string>("sensitive"));
}

TEST_CASE("names the content filter that blocked a response", "[openai-compatible-chat]") {
  const auto finish = [](const Json &choice) -> schema::FinishDetails {
    Json full = choice;
    full["finish_reason"] = "content_filter";
    const Json event{{"id", "chatcmpl_fixture"}, {"choices", Json::array({full})}};
    const std::string body = sseEvents({event});
    auto result = runGenerate(fixtureRequest(), fixedSse(body));
    REQUIRE(result);
    return result.value().finish;
  };

  const auto copilot = finish(Json{{"delta", {{"copilot_annotations", {{"TextCopyright", Json::array({Json{{"id", 1}}})}}}}}});
  REQUIRE(copilot.reason == schema::FinishReason::content_filter);
  REQUIRE(copilot.detail == std::optional<std::string>("TextCopyright"));

  const auto results = finish(Json{
      {"delta", Json::object()},
      {"content_filter_results",
       {{"hate", {{"filtered", false}}}, {"violence", {{"filtered", true}}}}},
  });
  REQUIRE(results.reason == schema::FinishReason::content_filter);
  REQUIRE(results.detail == std::optional<std::string>("violence"));
}

TEST_CASE("preserves late text and reasoning for replay without changing the finished tool call",
          "[openai-compatible-chat]") {
  const Json details =
      Json::array({Json{{"type", "reasoning.encrypted"}, {"data", "opaque"}, {"id", "late-reasoning"}}});
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_content", "First"}}),
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
                                                        {"id", "call_1"},
                                                        {"function", {{"name", "lookup"}, {"arguments", "{}"}}}}})}}),
      deltaChunk(Json::object(), std::string("tool_calls")),
      deltaChunk(Json{{"content", " world"}}),
      deltaChunk(Json{{"refusal", " (refusal)"}}),
      deltaChunk(Json{{"reasoning_content", " then"}}),
      deltaChunk(Json{{"reasoning", " more"}}),
      deltaChunk(Json{{"reasoning_text", " thoughts"}, {"reasoning_details", details}}, std::string("stop")),
      usageChunk(Json::parse(R"({"prompt_tokens": 11, "completion_tokens": 7, "total_tokens": 18})")),
  });

  const TestResponse response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello world (refusal)");
  REQUIRE(response.reasoning == "First then more thoughts");
  REQUIRE(response.finish.reason == schema::FinishReason::tool_calls);
  REQUIRE(response.finish.raw == std::optional<std::string>("tool_calls"));
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->inputTokens == std::optional<double>(11));
  REQUIRE(response.usage->outputTokens == std::optional<double>(7));
  REQUIRE(response.toolCalls.size() == 1);
  REQUIRE(response.toolCalls[0].id == "call_1");
  REQUIRE(response.toolCalls[0].name == "lookup");
  REQUIRE(response.toolCalls[0].input == Json::object());

  const auto ends = reasoningEnds(response.events);
  REQUIRE(ends.size() == 1);
  auto reasoningEnd = std::find_if(response.events.begin(), response.events.end(),
                                   [](const schema::StreamEvent &event) {
                                     return eventType(event) == "reasoning-end";
                                   });
  auto toolCall =
      std::find_if(response.events.begin(), response.events.end(), [](const schema::StreamEvent &event) {
        return eventType(event) == "tool-call";
      });
  REQUIRE(reasoningEnd != response.events.end());
  REQUIRE(toolCall != response.events.end());
  REQUIRE(reasoningEnd < toolCall);

  text::RequestInput replayInput;
  replayInput.model = fixtureModel();
  replayInput.messages = {text::MessageInput(schema::Message(response.message))};
  const Json replay = compileBody(replayInput);
  requireMatches(replay["messages"][0], Json::parse(R"json({
    "role": "assistant",
    "content": "Hello world (refusal)",
    "reasoning_content": "First then more thoughts",
    "reasoning_details": [{"type": "reasoning.encrypted", "data": "opaque", "id": "late-reasoning"}]
  })json"));
}

TEST_CASE("replays the latest reasoning_opaque with the concatenated reasoning text",
          "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_text", "Read the readme first."}}),
      deltaChunk(Json{
          {"reasoning_opaque", "opaque-first"},
          {"tool_calls", Json::array({Json{{"index", 0},
                                            {"id", "call_first"},
                                            {"function", {{"name", "read"}, {"arguments", "{}"}}}}})},
      }),
      deltaChunk(Json{{"reasoning_text", " Then the manifest."}}),
      deltaChunk(Json{
          {"reasoning_opaque", "opaque-second"},
          {"tool_calls", Json::array({Json{{"index", 1},
                                            {"id", "call_second"},
                                            {"function", {{"name", "read"}, {"arguments", "{}"}}}}})},
      }),
      deltaChunk(Json::object(), std::string("tool_calls")),
  });

  const TestResponse response = okResponse(runAwaitable(generateResponse(copilotRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "Read the readme first. Then the manifest.");
  const auto ends = reasoningEnds(response.events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native.has_value());
  requireMatches(*ends[0].native, Json::parse(R"({
    "github-copilot": {"reasoningField": "reasoning_text", "reasoningOpaque": "opaque-second"}
  })"));
  REQUIRE(response.toolCalls.size() == 2);
  REQUIRE(response.toolCalls[0].id == "call_first");
  REQUIRE(response.toolCalls[1].id == "call_second");

  text::RequestInput replayInput;
  replayInput.model = copilotModel();
  replayInput.messages = {text::MessageInput(schema::Message(response.message))};
  const Json replay = compileBody(replayInput);
  requireMatches(replay["messages"][0], Json::parse(R"({
    "role": "assistant",
    "content": null,
    "reasoning_text": "Read the readme first. Then the manifest.",
    "reasoning_opaque": "opaque-second"
  })"));
}

TEST_CASE("keeps a reasoning_opaque that arrives without reasoning text", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Checking."}, {"reasoning_opaque", "opaque-only"}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
                                                        {"id", "call_1"},
                                                        {"function", {{"name", "read"}, {"arguments", "{}"}}}}})}}),
      deltaChunk(Json::object(), std::string("tool_calls")),
  });

  const TestResponse response = okResponse(runAwaitable(generateResponse(copilotRequest(), fixedSse(body))));
  REQUIRE(response.reasoning.empty());
  const auto ends = reasoningEnds(response.events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native.has_value());
  requireMatches(*ends[0].native, Json::parse(R"({
    "github-copilot": {"reasoningOpaque": "opaque-only"}
  })"));

  text::RequestInput replayInput;
  replayInput.model = copilotModel();
  replayInput.messages = {text::MessageInput(schema::Message(response.message))};
  const Json replay = compileBody(replayInput);
  REQUIRE(replay["messages"][0] == Json::parse(R"({
    "role": "assistant",
    "content": "Checking.",
    "tool_calls": [{"id": "call_1", "type": "function", "function": {"name": "read", "arguments": "{}"}}],
    "reasoning_opaque": "opaque-only"
  })"));
}

TEST_CASE("rejects tool changes after a terminal chunk", "[openai-compatible-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), std::string("stop")),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
                                                        {"id", "call_1"},
                                                        {"function", {{"name", "lookup"}, {"arguments", "{}"}}}}})}}),
  });
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE_FALSE(result);
  const schema::AIError &error = result.error();
  REQUIRE(error.message().find("OpenAI Chat received content after the finish reason") != std::string::npos);
  REQUIRE(schema::tag(error.reason) == "InvalidOutput");
  const auto &reason = std::get<schema::InvalidOutput>(error.reason);
  REQUIRE(reason.body.has_value());
  requireMatches(Json::parse(*reason.body), Json::parse(R"({
    "choices": [{"delta": {"tool_calls": [{"id": "call_1"}]}}]
  })"));
}
