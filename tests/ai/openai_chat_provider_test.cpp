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
#include "ai/provider.hpp"
#include "ai/providers/azure.hpp"
#include "ai/providers/openai.hpp"
#include "ai/providers/openai_compatible.hpp"
#include "ai/providers/xai.hpp"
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
#include "ai/utils/json.hpp"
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
namespace provider = lazycode::ai::provider;
namespace route_auth = lazycode::ai::route::auth;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;
using lazycode::ai::ApiKeyInput;
using ResponseResult = lazycode::Result<executor::HttpResponse, schema::AIError>;
using GenerateResult = lazycode::Result<schema::TextResponse, schema::AIError>;
using CompileResult = lazycode::Result<client::CompiledRequest, schema::AIError>;

struct SseText {
  std::string value;
};

std::string sseEvents(std::initializer_list<Json> chunks) {
  std::string out;
  for (const auto &chunk : chunks) out += "data: " + chunk.dump() + "\n\n";
  out += "data: [DONE]\n\n";
  return out;
}

Json deltaChunk(const Json &delta, std::optional<std::string> finishReason = std::nullopt) {
  Json choice{{"delta", delta}, {"finish_reason", finishReason ? Json(*finishReason) : Json(nullptr)}};
  return Json{{"id", "chatcmpl_fixture"}, {"choices", Json::array({choice})}, {"usage", nullptr}};
}

[[maybe_unused]] Json usageChunk(const Json &usage) {
  return Json{{"id", "chatcmpl_fixture"}, {"choices", Json::array()}, {"usage", usage}};
}

[[maybe_unused]] Json toolEntry(int index, std::optional<std::string> id = std::nullopt, std::optional<std::string> name = std::nullopt,
               std::optional<std::string> arguments = std::nullopt, Json extraContent = Json()) {
  Json entry{{"index", index}};
  if (id) entry["id"] = *id;
  Json function = Json::object();
  if (name) function["name"] = *name;
  if (arguments) function["arguments"] = *arguments;
  if (!function.empty()) entry["function"] = std::move(function);
  if (!extraContent.is_null()) entry["extra_content"] = std::move(extraContent);
  return entry;
}

[[maybe_unused]] Json toolChunk(const Json &entry) { return deltaChunk(Json{{"tool_calls", Json::array({entry})}}); }

schema::ToolDefinition definition(const std::string &name, const std::string &description = "Lookup data") {
  schema::ToolDefinition out;
  out.name = name;
  out.description = description;
  out.inputSchema = Json::parse(R"({"type": "object"})");
  return out;
}

model::Model testModel(const std::string &id = "gpt-4o-mini", const std::string &providerID = "openai",
                       std::optional<std::string> baseURL = std::string("https://api.openai.test/v1/")) {
  api::LanguageApi value = openai::api();
  if (baseURL) value.host.baseURL = api::BaseURL(*baseURL);
  value.host.metadataKey = "openai";
  value.auth = route_auth::Authentication(route_auth::bearer("test"));
  model::Model out;
  out.kind = api::Kind::language;
  out.id = id;
  out.provider = providerID;
  out.language = model::LanguageFields{.api = std::move(value)};
  out.auth = auth_source::sourceOf(out.language->api.auth);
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

[[maybe_unused]] text::RequestInput fixtureRequest() {
  auto out = baseRequest(testModel());
  out.system = Json("You are concise.");
  return out;
}

CompileResult compileRaw(const text::RequestInput &input) {
  return runAwaitable(client::compileRequest(text::request(input)));
}

client::CompiledRequest compileOk(const text::RequestInput &input) {
  auto compiled = compileRaw(input);
  INFO((compiled ? std::string("compiled") : compiled.error().message()));
  REQUIRE(compiled);
  return compiled.value();
}

Json compileBody(const text::RequestInput &input) {
  auto compiled = compileOk(input);
  REQUIRE(compiled.body.has_value());
  return *compiled.body;
}

schema::AIError compileError(const text::RequestInput &input) {
  auto compiled = compileRaw(input);
  REQUIRE_FALSE(compiled);
  return compiled.error();
}

executor::Execute fixedHttp(std::string body, int status = 200, std::string contentType = "text/event-stream") {
  return [body = std::move(body), status, contentType = std::move(contentType)](
             const executor::HttpRequest &request, const executor::HttpMiddleware &,
             const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    executor::HttpResponse response;
    response.request = request;
    response.status = status;
    if (!contentType.empty()) response.headers["content-type"] = contentType;
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return co_await executor::statusError(std::move(response));
  };
}

[[maybe_unused]] executor::Execute fixedSse(std::string body) { return fixedHttp(std::move(body)); }

[[maybe_unused]] Json parserState(const model::Model &value = testModel()) { return openai::initialState(text::request(baseRequest(value))); }

using Events = std::vector<schema::StreamEvent>;

Events stepEvents(Json &state, const Json &event) {
  auto result = runAwaitable(openai::step(state, event));
  REQUIRE(result);
  state = result.value().first;
  return result.value().second;
}

Events drive(Json &state, std::initializer_list<Json> events) {
  Events out;
  for (const auto &event : events)
    for (auto &produced : stepEvents(state, event)) out.push_back(std::move(produced));
  return out;
}

Events halt(Json &state) {
  auto result = runAwaitable(openai::finishEvents(state));
  REQUIRE(result);
  return result.value();
}

[[maybe_unused]] Events driveAll(Json &state, std::initializer_list<Json> events) {
  Events out = drive(state, events);
  for (auto &event : halt(state)) out.push_back(std::move(event));
  return out;
}

template <class T>
std::vector<T> ofType(const Events &events) {
  std::vector<T> out;
  for (const auto &event : events)
    if (const auto *value = std::get_if<T>(&event)) out.push_back(*value);
  return out;
}

[[maybe_unused]] std::string joined(const Events &events, bool reasoning) {
  std::string out;
  for (const auto &event : events) {
    if (!reasoning)
      if (const auto *delta = std::get_if<schema::TextDelta>(&event)) out += delta->text;
    if (reasoning)
      if (const auto *delta = std::get_if<schema::ReasoningDelta>(&event)) out += delta->text;
  }
  return out;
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

[[maybe_unused]] asio::awaitable<TestResponseResult> generateResponse(const text::RequestInput &input, executor::Execute execute) {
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

[[maybe_unused]] TestResponse okResponse(TestResponseResult result) {
  INFO((result ? std::string("ok") : result.error().message()));
  REQUIRE(result);
  return std::move(result).value();
}

GenerateResult runGenerate(const text::RequestInput &input, executor::Execute execute) {
  auto service = client::textOperations(executor::Interface{std::move(execute)});
  return runAwaitable(runtime::generate(service, text::request(input)));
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

Json encodePart(const std::variant<schema::TextPart, schema::ReasoningPart, schema::ToolCallPart,
                                   schema::MediaPart> &part) {
  return std::visit([](const auto &value) { return lazycode::schema::encode(value); }, part);
}

[[maybe_unused]] text::RequestInput requestWithMessages(std::vector<schema::Message> messages) {
  text::RequestInput input;
  input.model = testModel();
  for (auto &message : messages) input.messages.push_back(text::MessageInput(std::move(message)));
  return input;
}

template <class... Rest>
text::RequestInput requestWithMessages(schema::Message first, Rest... rest) {
  std::vector<schema::Message> messages;
  messages.push_back(std::move(first));
  (messages.push_back(schema::Message(std::move(rest))), ...);
  return requestWithMessages(std::move(messages));
}

provider::Settings openaiSettings(const std::string &key = "test") {
  provider::Settings settings;
  provider::ApiKeySetting apiKey = ApiKeyInput(key);
  settings.apiKey = apiKey;
  settings.baseURL = std::string("https://api.openai.test/v1/");
  return settings;
}

model::Model openaiProviderModel(const std::string &modelID, const std::string &apiName,
                                 const std::string &baseURL = "https://api.openai.test/v1/",
                                 const std::string &key = "test") {
  auto settings = openaiSettings(key);
  settings.baseURL = baseURL;
  auto built = lazycode::ai::providers::openai::openai(settings);
  INFO((built ? std::string("built") : built.error().message()));
  REQUIRE(built);
  provider::Definition def;
  def.api = apiName;
  auto selected = built.value().language(modelID, def);
  INFO((selected ? std::string("selected") : selected.error().message()));
  REQUIRE(selected);
  return selected.value();
}

Json mediaObj(media::Asset asset, std::optional<std::string> filename = std::nullopt) {
  schema::MediaPart part{std::move(asset), std::move(filename), std::nullopt, std::nullopt};
  return lazycode::schema::encode(part);
}

schema::Message assistantCalls(std::initializer_list<schema::ToolCallPart> calls) {
  Json content = Json::array();
  for (const auto &call : calls) content.push_back(lazycode::schema::encode(call));
  return schema::makeAssistant(content);
}

schema::ToolResultPart toolPart(const std::string &id, const std::string &name, const Json &result) {
  schema::ToolResultPart part;
  part.id = id;
  part.name = name;
  part.result = schema::defaultToolResultValue(result);
  return part;
}

schema::ToolResultPart contentPart(const std::string &id, const std::string &name, const Json &value) {
  schema::ToolResultPart part;
  part.id = id;
  part.name = name;
  part.result = schema::makeToolResultValue(value, std::string("content"));
  return part;
}

}  // namespace

TEST_CASE("writes reasoning to a configured custom field on every assistant message", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("vendor_reasoning");
  auto selected = testModel();
  selected.language->compatibility = compatibility;

  schema::ReasoningPart reasoning;
  reasoning.text = "thinking";
  reasoning.native = schema::NativeMetadata(Json{{"openai", {{"reasoningField", "reasoning"}}}});
  auto input = baseRequest(selected);
  input.prompt.reset();
  input.messages = {
      text::MessageInput(schema::makeAssistant(Json::array(
          {encodePart(reasoning), encodePart(schema::TextPart{.text = "Hello"})}))),
      text::MessageInput(schema::assistant("Done")),
  };

  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "vendor_reasoning": "thinking"},
    {"role": "assistant", "content": "Done", "vendor_reasoning": ""}
  ])"));
}

TEST_CASE("preserves observed reasoning fields when reasoning is required", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireReasoning = true;
  auto selected = testModel();
  selected.language->compatibility = compatibility;

  schema::ReasoningPart reasoning;
  reasoning.text = "thinking";
  reasoning.native = schema::NativeMetadata(Json{{"openai", {{"reasoningField", "reasoning_text"}}}});
  auto input = baseRequest(selected);
  input.prompt.reset();
  input.messages = {
      text::MessageInput(schema::makeAssistant(Json::array(
          {encodePart(reasoning), encodePart(schema::TextPart{.text = "Hello"})}))),
      text::MessageInput(schema::assistant("Done")),
  };

  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning_text": "thinking"},
    {"role": "assistant", "content": "Done", "reasoning_content": ""}
  ])"));
}

TEST_CASE("omits empty configured reasoning fields when reasoning is explicitly optional", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("reasoning_text");
  compatibility.requireReasoning = false;
  auto selected = testModel();
  selected.language->compatibility = compatibility;

  auto input = baseRequest(selected);
  input.prompt.reset();
  input.messages = {
      text::MessageInput(schema::makeAssistant(Json::array(
          {encodePart(schema::ReasoningPart{.text = "thinking"}), encodePart(schema::TextPart{.text = "Hello"})}))),
      text::MessageInput(schema::assistant("Done")),
  };

  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning_text": "thinking"},
    {"role": "assistant", "content": "Done"}
  ])"));
}

TEST_CASE("rejects reasoning fields that conflict with assistant message fields", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("content");
  auto selected = testModel();
  selected.language->compatibility = compatibility;

  auto input = baseRequest(selected);
  input.prompt.reset();
  input.messages = {text::MessageInput(schema::makeAssistant(
      Json::array({encodePart(schema::ReasoningPart{.text = "thinking"})})))};

  const auto error = compileError(input);
  REQUIRE(error.message().find("reserved field content") != std::string::npos);
}

TEST_CASE("maps OpenAI provider options to Chat options", "[openai-chat]") {
  auto selected = openaiProviderModel("gpt-4o-mini", "chat-completions");
  auto input = baseRequest(selected);
  input.prompt = Json("think");
  input.native = schema::NativeOptions(Json{{"reasoningEffort", "max"}});
  const Json body = compileBody(input);
  REQUIRE(body["store"] == Json(false));
  REQUIRE(body["reasoning_effort"] == Json("max"));
}

TEST_CASE("keeps valid Chat options when a sibling option is malformed", "[openai-chat]") {
  auto selected = openaiProviderModel("gpt-4o-mini", "chat-completions");
  auto input = baseRequest(selected);
  input.prompt = Json("think");
  input.native = schema::NativeOptions(
      Json{{"store", true}, {"reasoningEffort", "max"}, {"topLogprobs", 25}});
  const Json body = compileBody(input);
  REQUIRE(body["store"] == Json(true));
  REQUIRE(body["reasoning_effort"] == Json("max"));
}

TEST_CASE("maps shared OpenAI options to Chat fields", "[openai-chat]") {
  auto selected = openaiProviderModel("gpt-5-nano", "chat-completions");
  auto input = baseRequest(selected);
  input.prompt = Json("Hello");
  input.tools.push_back(text::ToolInput(definition("lookup")));
  input.native = schema::NativeOptions(Json{
      {"store", true},
      {"serviceTier", "flex"},
      {"textVerbosity", "low"},
      {"parallelToolCalls", false},
      {"metadata", Json{{"source", "test"}}},
      {"safetyIdentifier", "user-hash"},
  });
  const Json body = compileBody(input);
  requireMatches(body, Json::parse(R"({
    "store": true,
    "service_tier": "flex",
    "verbosity": "low",
    "parallel_tool_calls": false,
    "metadata": {"source": "test"},
    "safety_identifier": "user-hash"
  })"));
  REQUIRE_FALSE(body.contains("text"));
}

TEST_CASE("maps the xAI Chat prompt cache key to conversation affinity header only", "[openai-chat]") {
  provider::Settings settings;
  provider::ApiKeySetting apiKey = ApiKeyInput("test");
  settings.apiKey = apiKey;
  settings.baseURL = std::string("https://api.x.ai/v1");
  auto built = lazycode::ai::providers::xai::xai(settings);
  REQUIRE(built);
  provider::Definition def;
  def.api = "chat-completions";
  auto selected = built.value().language("grok-4.5", def);
  REQUIRE(selected);

  auto input = baseRequest(selected.value());
  input.prompt = Json("Hello");
  input.affinity = std::string("session_123");

  std::optional<std::string> seenHeader;
  std::optional<Json> seenBody;
  executor::Execute dynamicResponse = [&](const executor::HttpRequest &request,
                                          const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    if (auto it = request.headers.find("x-grok-conv-id"); it != request.headers.end()) seenHeader = it->second;
    if (request.body) seenBody = Json::parse(*request.body);
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>(
        {sseEvents({deltaChunk(Json::object(), std::string("stop"))})});
    co_return ResponseResult::ok(std::move(response));
  };

  auto result = runGenerate(input, dynamicResponse);
  REQUIRE(result);
  REQUIRE(seenHeader == std::optional<std::string>("session_123"));
  REQUIRE(seenBody.has_value());
  REQUIRE_FALSE(seenBody->contains("prompt_cache_key"));
}

TEST_CASE("passes through custom OpenAI-compatible reasoning effort strings", "[openai-chat]") {
  auto input = baseRequest(testModel());
  input.prompt = Json("think");
  input.native = schema::NativeOptions(Json{{"reasoningEffort", "experimental"}});
  REQUIRE(compileBody(input)["reasoning_effort"] == Json("experimental"));
}

TEST_CASE("adds native query params to the Chat Completions URL", "[openai-chat]") {
  auto selected = testModel();
  selected.language->api.query = api::StringRecord{{"api-version", "v1"}};
  auto input = baseRequest(selected);
  input.system = Json("You are concise.");

  std::optional<std::string> seenUrl;
  executor::Execute dynamicResponse = [&](const executor::HttpRequest &request,
                                          const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seenUrl = request.url;
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>(
        {sseEvents({deltaChunk(Json::object(), std::string("stop"))})});
    co_return ResponseResult::ok(std::move(response));
  };

  auto result = runGenerate(input, dynamicResponse);
  REQUIRE(result);
  REQUIRE(seenUrl == std::optional<std::string>("https://api.openai.test/v1/chat/completions?api-version=v1"));
}

TEST_CASE("uses Azure api-key header for static OpenAI Chat keys", "[openai-chat]") {
  provider::Settings settings;
  provider::ApiKeySetting apiKey = ApiKeyInput("azure-key");
  settings.apiKey = apiKey;
  settings.baseURL = std::string("https://opencode-test.openai.azure.com/openai/");
  settings.headers = std::map<std::string, std::string>{{"authorization", "Bearer stale"}};
  auto built = lazycode::ai::providers::azure::azure(settings);
  INFO((built ? std::string("built") : built.error().message()));
  REQUIRE(built);
  provider::Definition def;
  def.api = "chat-completions";
  auto selected = built.value().language("gpt-4o-mini", def);
  REQUIRE(selected);

  auto input = baseRequest(selected.value());
  input.system = Json("You are concise.");

  std::optional<std::string> seenUrl;
  std::optional<std::string> seenKey;
  std::optional<std::string> seenAuth;
  executor::Execute dynamicResponse = [&](const executor::HttpRequest &request,
                                          const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seenUrl = request.url;
    if (auto it = request.headers.find("api-key"); it != request.headers.end()) seenKey = it->second;
    if (auto it = request.headers.find("authorization"); it != request.headers.end()) seenAuth = it->second;
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>(
        {sseEvents({deltaChunk(Json::object(), std::string("stop"))})});
    co_return ResponseResult::ok(std::move(response));
  };

  auto result = runGenerate(input, dynamicResponse);
  REQUIRE(result);
  REQUIRE(seenUrl == std::optional<std::string>(
                        "https://opencode-test.openai.azure.com/openai/v1/chat/completions?api-version=v1"));
  REQUIRE(seenKey == std::optional<std::string>("azure-key"));
  REQUIRE_FALSE(seenAuth.has_value());
}

TEST_CASE("applies serializable HTTP overlays after payload lowering", "[openai-chat]") {
  auto selected = testModel();
  selected.language->api.auth = route_auth::Authentication(route_auth::bearer("fresh-key"));
  schema::RequestOptions options;
  schema::HttpOptions modelHttp;
  modelHttp.headers = std::map<std::string, std::string>{{"authorization", "Bearer stale"}};
  options.http = modelHttp;
  selected.language->options = options;
  selected.auth = auth_source::sourceOf(selected.language->api.auth);

  auto input = baseRequest(selected);
  input.system = Json("You are concise.");
  schema::RequestHttpOptions http;
  http.headers = std::map<std::string, std::string>{{"authorization", "Bearer request"}, {"x-custom", "yes"}};
  http.body = Json{{"metadata", Json{{"source", "test"}}}};
  http.query = std::map<std::string, std::string>{{"debug", "1"}};
  input.http = http;

  std::optional<std::string> seenUrl;
  std::optional<std::string> seenAuth;
  std::optional<std::string> seenCustom;
  std::optional<Json> seenBody;
  executor::Execute dynamicResponse = [&](const executor::HttpRequest &request,
                                          const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seenUrl = request.url;
    if (auto it = request.headers.find("authorization"); it != request.headers.end()) seenAuth = it->second;
    if (auto it = request.headers.find("x-custom"); it != request.headers.end()) seenCustom = it->second;
    if (request.body) seenBody = Json::parse(*request.body);
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>(
        {sseEvents({deltaChunk(Json::object(), std::string("stop"))})});
    co_return ResponseResult::ok(std::move(response));
  };

  auto result = runGenerate(input, dynamicResponse);
  REQUIRE(result);
  REQUIRE(seenUrl == std::optional<std::string>("https://api.openai.test/v1/chat/completions?debug=1"));
  REQUIRE(seenAuth == std::optional<std::string>("Bearer fresh-key"));
  REQUIRE(seenCustom == std::optional<std::string>("yes"));
  REQUIRE(seenBody.has_value());
  requireMatches(*seenBody, Json::parse(R"({
    "stream": true,
    "stream_options": {"include_usage": true},
    "metadata": {"source": "test"}
  })"));
}

TEST_CASE("replays Gemini thought signatures as tool call extra content", "[openai-chat]") {
  schema::ToolCallPart first;
  first.id = "call_1";
  first.name = "lookup";
  first.input = Json{{"city", "Paris"}};
  first.native = schema::NativeMetadata(Json{
      {"openai", {{"extraContent", Json{{"google", {{"thought_signature", "sig_1"}}}}}}}});
  schema::ToolCallPart second;
  second.id = "call_2";
  second.name = "lookup";
  second.input = Json{{"city", "Tokyo"}};
  auto input = requestWithMessages({
      schema::makeUser(Json("Weather in Paris and Tokyo?")),
      schema::makeAssistant(Json::array({lazycode::schema::encode(first), lazycode::schema::encode(second)})),
      schema::makeTool({toolPart("call_1", "lookup", Json("Sunny")),
                        toolPart("call_2", "lookup", Json("Rainy"))}),
  });
  const Json body = compileBody(input);
  const Json expected = Json::parse(R"([
    {
      "id": "call_1",
      "type": "function",
      "function": {"name": "lookup", "arguments": "{\"city\":\"Paris\"}"},
      "extra_content": {"google": {"thought_signature": "sig_1"}}
    },
    {
      "id": "call_2",
      "type": "function",
      "function": {"name": "lookup", "arguments": "{\"city\":\"Tokyo\"}"}
    }
  ])");
  REQUIRE(body["messages"][1]["tool_calls"] == expected);
}

TEST_CASE("preserves structured tool errors for the model", "[openai-chat]") {
  schema::ToolCallPart call;
  call.id = "call_1";
  call.name = "bash";
  call.input = Json::object();
  const Json error = Json::parse(R"({"error":{"type":"unknown","message":"Tool execution interrupted"}})");
  schema::ToolResultPart result;
  result.id = "call_1";
  result.name = "bash";
  result.result = schema::makeToolResultValue(error, std::string("error"));
  auto input = requestWithMessages({assistantCalls({call}), schema::makeTool({result})});
  const Json body = compileBody(input);
  REQUIRE(body["messages"].back() ==
          Json{{"role", "tool"}, {"tool_call_id", "call_1"},
               {"content", lazycode::ai::utils::json::encodeJson(error)}});
}

TEST_CASE("continues image tool results as vision input without base64 text", "[openai-chat]") {
  schema::ToolCallPart call;
  call.id = "call_image";
  call.name = "read";
  call.input = Json{{"path", "pixel.png"}};
  const Json content = Json::parse(R"([
    {"type": "text", "text": "Image read successfully"},
    {"type": "file", "uri": "data:image/png;base64,AAECAw==", "mime": "image/png", "name": "pixel.png"}
  ])");
  auto input = requestWithMessages({assistantCalls({call}), schema::makeTool({contentPart("call_image", "read", content)})});
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {
      "role": "assistant",
      "content": null,
      "tool_calls": [
        {"id": "call_image", "type": "function", "function": {"name": "read", "arguments": "{\"path\":\"pixel.png\"}"}}
      ]
    },
    {"role": "tool", "tool_call_id": "call_image", "content": "Image read successfully"},
    {
      "role": "user",
      "content": [
        {"type": "text", "text": "pixel.png"},
        {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAECAw=="}}
      ]
    }
  ])"));
  REQUIRE(body["messages"].dump().find("\"content\":\"AAECAw==\"") == std::string::npos);
}

TEST_CASE("bridges image tool results before their synthetic user message when required", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireAssistantAfterTool = true;
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  schema::ToolCallPart call;
  call.id = "call_image";
  call.name = "read";
  call.input = Json::object();
  const Json content = Json::parse(R"([
    {"type": "file", "uri": "data:image/png;base64,AAECAw==", "mime": "image/png", "name": "pixel.png"}
  ])");
  auto input = requestWithMessages({assistantCalls({call}), schema::makeTool({contentPart("call_image", "read", content)})});
  input.model = selected;
  const Json body = compileBody(input);
  std::vector<std::string> roles;
  for (const auto &message : body["messages"]) roles.push_back(message["role"].get<std::string>());
  REQUIRE(roles == std::vector<std::string>{"assistant", "tool", "assistant", "user"});
  REQUIRE(body["messages"][2] == Json{{"role", "assistant"}, {"content", "Done."}});
}

TEST_CASE("bridges a system update sent as a user message after a tool result when required (#64820)", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireAssistantAfterTool = true;
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  schema::ToolCallPart call;
  call.id = "call_edit";
  call.name = "edit";
  call.input = Json::object();
  auto input = requestWithMessages({
      schema::makeUser(Json("Edit AGENTS.md.")),
      assistantCalls({call}),
      schema::makeTool({toolPart("call_edit", "edit", Json("ok"))}),
      schema::makeSystem(Json("Instructions updated.")),
  });
  input.model = selected;
  const Json body = compileBody(input);
  std::vector<std::string> roles;
  for (const auto &message : body["messages"]) roles.push_back(message["role"].get<std::string>());
  REQUIRE(roles == std::vector<std::string>{"user", "assistant", "tool", "assistant", "user"});
  REQUIRE(body["messages"][3] == Json{{"role", "assistant"}, {"content", "Done."}});
}

TEST_CASE("merges consecutive user messages when the template needs alternating roles (#73194)", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireAssistantAfterTool = true;
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  auto input = requestWithMessages({
      schema::makeUser(Json("Before.")),
      schema::makeAssistant(Json::array({Json{{"type", "reasoning"}, {"text", "hidden"}}})),
      schema::makeUser(Json("Retry.")),
      schema::makeAssistant(Json("Done.")),
      schema::makeSystem(Json("Instructions updated.")),
      schema::makeUser(Json::array({
          Json{{"type", "text"}, {"text", "Look:"}},
          mediaObj(media::base64("AAEC", "image/png")),
      })),
  });
  input.model = selected;
  const Json body = compileBody(input);
  std::vector<std::string> roles;
  for (const auto &message : body["messages"]) roles.push_back(message["role"].get<std::string>());
  REQUIRE(roles == std::vector<std::string>{"user", "assistant", "user"});
  REQUIRE(body["messages"][0] == Json{{"role", "user"}, {"content", "Before.\nRetry."}});
  requireMatches(body["messages"][2], Json::parse(R"({
    "role": "user",
    "content": [
      {"type": "text"},
      {"type": "text", "text": "Look:"},
      {"type": "image_url"}
    ]
  })"));
  REQUIRE(body["messages"][2]["content"][0]["text"].get<std::string>().find("Instructions updated.") != std::string::npos);
}

TEST_CASE("orders parallel tool responses before one aggregated vision message", "[openai-chat]") {
  schema::ToolCallPart first;
  first.id = "call_1";
  first.name = "read";
  first.input = Json::object();
  schema::ToolCallPart second = first;
  second.id = "call_2";
  auto toolMessage = schema::makeMessage(Json{
      {"role", "tool"},
      {"content", Json::array({
          Json{{"type", "tool-result"}, {"id", "call_1"}, {"name", "read"},
               {"result", Json{{"type", "content"},
                               {"value", Json::array({Json{{"type", "file"}, {"uri", "data:image/png;base64,AAEC"},
                                                           {"mime", "image/png"}}})}}}},
          Json{{"type", "tool-result"}, {"id", "call_2"}, {"name", "read"},
               {"result", Json{{"type", "content"},
                               {"value", Json::array({Json{{"type", "file"}, {"uri", "data:image/jpeg;base64,/9j/"},
                                                           {"mime", "image/jpeg"}}})}}}},
      })},
  });
  auto input = requestWithMessages({assistantCalls({first, second}), std::move(toolMessage)});
  const Json body = compileBody(input);
  const Json expected = Json::parse(R"([
    {"role": "tool", "tool_call_id": "call_1", "content": ""},
    {"role": "tool", "tool_call_id": "call_2", "content": ""},
    {"role": "user", "content": [
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAEC"}},
      {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,/9j/"}}
    ]}
  ])");
  Json tail = Json::array();
  for (std::size_t i = 1; i < body["messages"].size(); ++i) tail.push_back(body["messages"][i]);
  REQUIRE(tail == expected);
}

TEST_CASE("labels named hoisted tool media while skipping unnamed, empty-named, and PDF attachments", "[openai-chat]") {
  std::vector<schema::ToolCallPart> calls;
  for (int i = 1; i <= 5; ++i) {
    calls.push_back(schema::ToolCallPart{
        .id = "call_" + std::to_string(i), .name = "read", .input = Json::object()});
  }
  auto makeResult = [](const std::string &id, const Json &value) {
    return Json{{"type", "tool-result"}, {"id", id}, {"name", "read"},
                {"result", Json{{"type", "content"}, {"value", value}}}};
  };
  auto toolContent = Json::array({
      makeResult("call_1", Json::array({
          Json{{"type", "text"}, {"text", "Image read successfully: first.png [image/png]"}},
          Json{{"type", "file"}, {"uri", "data:image/png;base64,AAEC"}, {"mime", "image/png"}, {"name", "first.png"}},
          Json{{"type", "file"}, {"uri", "data:image/png;base64,AQID"}, {"mime", "image/png"}, {"name", ""}},
      })),
      makeResult("call_2", Json::array({
          Json{{"type", "text"}, {"text", "Image read successfully: second.jpg [image/jpeg]"}},
          Json{{"type", "file"}, {"uri", "data:image/jpeg;base64,/9j/"}, {"mime", "image/jpeg"}, {"name", "second.jpg"}},
          Json{{"type", "file"}, {"uri", "data:image/webp;base64,UklG"}, {"mime", "image/webp"}},
      })),
      makeResult("call_3", Json::array({
          Json{{"type", "file"}, {"uri", "data:audio/mpeg;base64,SUQz"}, {"mime", "audio/mpeg"}, {"name", "clip.mp3"}},
      })),
      makeResult("call_4", Json::array({
          Json{{"type", "file"}, {"uri", "https://example.com/clip.mp4"}, {"mime", "video/mp4"}, {"name", "clip.mp4"}},
      })),
      makeResult("call_5", Json::array({
          Json{{"type", "file"}, {"uri", "data:application/pdf;base64,JVBERi0="}, {"mime", "application/pdf"},
               {"name", "report.pdf"}},
      })),
  });
  auto input = requestWithMessages({
      schema::makeAssistant([&] {
        Json content = Json::array();
        for (const auto &call : calls) content.push_back(lazycode::schema::encode(call));
        return content;
      }()),
      schema::makeMessage(Json{{"role", "tool"}, {"content", toolContent}}),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"][1] == Json{{"role", "tool"}, {"tool_call_id", "call_1"},
                                      {"content", "Image read successfully: first.png [image/png]"}});
  REQUIRE(body["messages"][2] == Json{{"role", "tool"}, {"tool_call_id", "call_2"},
                                      {"content", "Image read successfully: second.jpg [image/jpeg]"}});
  REQUIRE(body["messages"][3] == Json{{"role", "tool"}, {"tool_call_id", "call_3"}, {"content", ""}});
  REQUIRE(body["messages"][4] == Json{{"role", "tool"}, {"tool_call_id", "call_4"}, {"content", ""}});
  REQUIRE(body["messages"][5] == Json{{"role", "tool"}, {"tool_call_id", "call_5"}, {"content", ""}});
  REQUIRE(body["messages"][6] == Json::parse(R"({
    "role": "user",
    "content": [
      {"type": "text", "text": "first.png"},
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAEC"}},
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AQID"}},
      {"type": "text", "text": "second.jpg"},
      {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,/9j/"}},
      {"type": "image_url", "image_url": {"url": "data:image/webp;base64,UklG"}},
      {"type": "text", "text": "clip.mp3"},
      {"type": "input_audio", "input_audio": {"data": "SUQz", "format": "mp3"}},
      {"type": "text", "text": "clip.mp4"},
      {"type": "video_url", "video_url": {"url": "https://example.com/clip.mp4"}},
      {"type": "file", "file": {"filename": "report.pdf", "file_data": "data:application/pdf;base64,JVBERi0="}}
    ]
  })"));
}

TEST_CASE("aggregates consecutive tool images with a following system update", "[openai-chat]") {
  auto input = requestWithMessages({
      schema::makeTool({contentPart("call_1", "read",
                                    Json::array({Json{{"type", "file"}, {"uri", "data:image/png;base64,AAEC"},
                                                      {"mime", "image/png"}}}))}),
      schema::makeTool({contentPart("call_2", "read",
                                    Json::array({Json{{"type", "file"}, {"uri", "data:image/webp;base64,UklG"},
                                                      {"mime", "image/webp"}}}))}),
      schema::makeSystem(Json("Inspect both images.")),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "tool", "tool_call_id": "call_1", "content": ""},
    {"role": "tool", "tool_call_id": "call_2", "content": ""},
    {"role": "user", "content": [
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAEC"}},
      {"type": "image_url", "image_url": {"url": "data:image/webp;base64,UklG"}},
      {"type": "text", "text": "<system-update>\nInspect both images.\n</system-update>"}
    ]}
  ])"));
}

TEST_CASE("appends system updates without replacing multipart user content", "[openai-chat]") {
  auto input = requestWithMessages({
      schema::makeUser(Json::array({mediaObj(media::base64("AAEC", "image/png"))})),
      schema::makeSystem(Json("Keep the image.")),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAEC"}},
      {"type": "text", "text": "<system-update>\nKeep the image.\n</system-update>"}
    ]}
  ])"));
}

TEST_CASE("passes encoded image media through without local validation", "[openai-chat]") {
  auto dataUrl = media::fromDataUrl("data:image/jpeg;base64,/9j/");
  REQUIRE(dataUrl);
  auto input = requestWithMessages({schema::makeUser(Json::array({
      mediaObj(media::base64("not-base64", "image/png")),
      mediaObj(dataUrl.value()),
      mediaObj(media::base64("PHN2Zz4=", "image/svg+xml")),
  }))});
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,not-base64"}},
      {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,/9j/"}},
      {"type": "image_url", "image_url": {"url": "data:image/svg+xml;base64,PHN2Zz4="}}
    ]}
  ])"));
}

TEST_CASE("preserves HTTP and HTTPS image URLs in user content", "[openai-chat]") {
  const std::vector<std::string> urls = {"https://example.com/image.png?size=64#preview",
                                         "http://example.com/image.jpg"};
  text::RequestInput input;
  input.model = testModel();
  Json prompt = Json::array();
  for (const auto &url : urls) prompt.push_back(mediaObj(media::url(url, std::string("image/png"))));
  input.prompt = prompt;
  const Json body = compileBody(input);
  Json expected = Json::array();
  for (const auto &url : urls)
    expected.push_back(Json{{"type", "image_url"}, {"image_url", {{"url", url}}}});
  REQUIRE(body["messages"] == Json::array({Json{{"role", "user"}, {"content", expected}}}));
}

TEST_CASE("preserves remote image URLs from tool results", "[openai-chat]") {
  const std::string url = "https://example.com/tool-image.png?version=2";
  schema::ToolCallPart call;
  call.id = "call_image";
  call.name = "read_image";
  call.input = Json::object();
  const Json content = Json::array({
      Json{{"type", "text"}, {"text", "Image attached."}},
      Json{{"type", "file"}, {"mime", "image/png"}, {"uri", url}},
  });
  auto input = requestWithMessages({
      schema::makeUser(Json("Describe the image.")),
      assistantCalls({call}),
      schema::makeTool({contentPart("call_image", "read_image", content)}),
  });
  const Json body = compileBody(input);
  bool found = false;
  for (const auto &message : body["messages"])
    if (message == Json{{"role", "tool"}, {"tool_call_id", "call_image"}, {"content", "Image attached."}}) found = true;
  REQUIRE(found);
  REQUIRE(body["messages"].back() == Json::parse(R"({
    "role": "user",
    "content": [{"type": "image_url", "image_url": {"url": "https://example.com/tool-image.png?version=2"}}]
  })"));
}

TEST_CASE("sends inline user and tool audio as raw base64 with Chat format names", "[openai-chat]") {
  schema::ToolCallPart call;
  call.id = "call_audio";
  call.name = "read";
  call.input = Json::object();
  const Json content = Json::array({
      Json{{"type", "text"}, {"text", "clip.mp3"}},
      Json{{"type", "file"}, {"mime", "audio/mpeg"}, {"uri", "data:audio/mpeg;base64,SUQz"}},
  });
  auto input = requestWithMessages({
      schema::makeUser(Json::array({mediaObj(media::bytes(std::vector<uint8_t>{82, 73, 70, 70},
                                                        std::string("audio/x-wav")))})) ,
      assistantCalls({call}),
      schema::makeTool({contentPart("call_audio", "read", content)}),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"][0] == Json{
      {"role", "user"},
      {"content", Json::array({Json{{"type", "input_audio"},
                                    {"input_audio", {{"data", "UklGRg=="}, {"format", "wav"}}}}})}});
  const std::size_t n = body["messages"].size();
  REQUIRE(body["messages"][n - 2] == Json{{"role", "tool"}, {"tool_call_id", "call_audio"}, {"content", "clip.mp3"}});
  REQUIRE(body["messages"][n - 1] == Json{
      {"role", "user"},
      {"content", Json::array({Json{{"type", "input_audio"},
                                    {"input_audio", {{"data", "SUQz"}, {"format", "mp3"}}}}})}});
}

TEST_CASE("rejects unsupported documents", "[openai-chat]") {
  auto input = requestWithMessages(
      {schema::makeUser(Json::array({mediaObj(media::base64("AAECAw==", "application/zip"))}))});
  const auto error = compileError(input);
  REQUIRE(error.message().find("OpenAI Chat does not support media type application/zip") != std::string::npos);
}

TEST_CASE("lowers inline PDFs as file parts", "[openai-chat]") {
  auto dataUrl = media::fromDataUrl("data:application/pdf;base64,JVBERi0=");
  REQUIRE(dataUrl);
  auto input = requestWithMessages({schema::makeUser(Json::array({
      Json{{"type", "text"}, {"text", "Summarize these."}},
      mediaObj(media::base64("JVBERi0=", "application/pdf"), "report.pdf"),
      mediaObj(dataUrl.value()),
  }))});
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "text", "text": "Summarize these."},
      {"type": "file", "file": {"filename": "report.pdf", "file_data": "data:application/pdf;base64,JVBERi0="}},
      {"type": "file", "file": {"filename": "document.pdf", "file_data": "data:application/pdf;base64,JVBERi0="}}
    ]}
  ])"));
}

TEST_CASE("moves PDFs from tool results into a follow-up user message", "[openai-chat]") {
  schema::ToolCallPart call;
  call.id = "call_pdf";
  call.name = "read";
  call.input = Json::object();
  const Json content = Json::array({
      Json{{"type", "text"}, {"text", "PDF read successfully"}},
      Json{{"type", "file"}, {"mime", "application/pdf"}, {"uri", "data:application/pdf;base64,JVBERi0="},
           {"name", "report.pdf"}},
  });
  auto input = requestWithMessages({
      schema::makeUser(Json("Read the report.")),
      assistantCalls({call}),
      schema::makeTool({contentPart("call_pdf", "read", content)}),
  });
  const Json body = compileBody(input);
  bool found = false;
  for (const auto &message : body["messages"])
    if (message == Json{{"role", "tool"}, {"tool_call_id", "call_pdf"}, {"content", "PDF read successfully"}})
      found = true;
  REQUIRE(found);
  REQUIRE(body["messages"].back() == Json::parse(R"({
    "role": "user",
    "content": [
      {"type": "file", "file": {"filename": "report.pdf", "file_data": "data:application/pdf;base64,JVBERi0="}}
    ]
  })"));
}

TEST_CASE("requires inline data for PDF and audio files", "[openai-chat]") {
  for (const std::string mediaType : {"application/pdf", "audio/wav"}) {
    auto input = requestWithMessages({schema::makeUser(
        Json::array({mediaObj(media::url("https://example.com/file", mediaType))}))});
    const auto error = compileError(input);
    REQUIRE(error.message().find("OpenAI Chat requires inline media") != std::string::npos);
  }
}

TEST_CASE("prepares raw and data URL image media as vision input", "[openai-chat]") {
  auto dataUrl = media::fromDataUrl("data:image/jpeg;base64,/9j/");
  REQUIRE(dataUrl);
  auto input = requestWithMessages({schema::makeUser(Json::array({
      mediaObj(media::base64("AAECAw==", "image/png")),
      mediaObj(dataUrl.value()),
  }))});
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AAECAw=="}},
      {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,/9j/"}}
    ]}
  ])"));
}

TEST_CASE("omits reasoning-only and reasoning-plus-whitespace assistant messages", "[openai-chat]") {
  auto input = requestWithMessages({
      schema::makeUser(Json("Before.")),
      schema::makeAssistant(Json::array({Json{{"type", "reasoning"}, {"text", "hidden"}}})),
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "still thinking"}},
          Json{{"type", "text"}, {"text", " \n\t "}},
      })),
      schema::makeUser(Json("Retry.")),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": "Before."},
    {"role": "user", "content": "Retry."}
  ])"));
}

TEST_CASE("preserves normal assistant messages with reasoning alongside text or tool calls", "[openai-chat]") {
  schema::ToolCallPart call;
  call.id = "call_1";
  call.name = "lookup";
  call.input = Json{{"query", "status"}};
  auto input = requestWithMessages({
      schema::makeUser(Json("Start.")),
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "plan"}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "check tool"}},
          lazycode::schema::encode(call),
      })),
      schema::makeTool({toolPart("call_1", "lookup", Json{{"ok", true}})}),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": "Start."},
    {"role": "assistant", "content": "Hello", "reasoning_content": "plan"},
    {
      "role": "assistant",
      "content": null,
      "tool_calls": [
        {"id": "call_1", "type": "function", "function": {"name": "lookup", "arguments": "{\"query\":\"status\"}"}}
      ],
      "reasoning_content": "check tool"
    },
    {"role": "tool", "tool_call_id": "call_1", "content": "{\"ok\":true}"}
  ])"));
}

TEST_CASE("parses text and usage stream fixtures", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"}, {"content", "Hello"}}),
      deltaChunk(Json{{"content", "!"}}),
      deltaChunk(Json::object(), "stop"),
      usageChunk(Json::parse(R"({
        "prompt_tokens": 5,
        "completion_tokens": 2,
        "total_tokens": 7,
        "prompt_tokens_details": {"cached_tokens": 1, "cache_write_tokens": 2},
        "completion_tokens_details": {"reasoning_tokens": 0}
      })")),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello!");
  REQUIRE(response.events.size() == 5);
  REQUIRE(std::holds_alternative<schema::TextStart>(response.events[0]));
  REQUIRE(std::holds_alternative<schema::TextDelta>(response.events[1]));
  REQUIRE(std::holds_alternative<schema::TextDelta>(response.events[2]));
  REQUIRE(std::holds_alternative<schema::TextEnd>(response.events[3]));
  REQUIRE(std::holds_alternative<schema::Finish>(response.events[4]));
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->inputTokens == std::optional<double>(5));
  REQUIRE(response.usage->outputTokens == std::optional<double>(2));
  REQUIRE(response.usage->nonCachedInputTokens == std::optional<double>(2));
  REQUIRE(response.usage->cacheReadInputTokens == std::optional<double>(1));
  REQUIRE(response.usage->cacheWriteInputTokens == std::optional<double>(2));
  REQUIRE(response.usage->reasoningTokens == std::optional<double>(0));
  REQUIRE(response.usage->totalTokens == std::optional<double>(7));
  REQUIRE(response.usage->native.has_value());
  REQUIRE(response.usage->native->contains("openai"));
}

TEST_CASE("finishes at the done sentinel without waiting for response EOF", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello");
  REQUIRE(std::holds_alternative<schema::Finish>(response.events.back()));
}

TEST_CASE("keeps a streamed refusal as assistant text and finishes it as content-filter", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"}, {"refusal", "I can't"}}),
      deltaChunk(Json{{"refusal", " help with that."}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "I can't help with that.");
  REQUIRE(response.finish.reason == schema::FinishReason::content_filter);
  REQUIRE(response.finish.raw == std::optional<std::string>("refusal"));
  REQUIRE(response.message.content.size() == 1);
  const auto *textPart = std::get_if<schema::TextPart>(&response.message.content[0]);
  REQUIRE(textPart != nullptr);
  REQUIRE(textPart->text == "I can't help with that.");

  auto replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "I can't help with that."}
  ])"));
}

TEST_CASE("orders metadata-only reasoning before refusal output", "[openai-chat]") {
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", Json::array()}}}}})}},
      deltaChunk(Json{{"refusal", "I can't help with that."}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.message.content.size() == 2);
  const auto *reasoning = std::get_if<schema::ReasoningPart>(&response.message.content[0]);
  REQUIRE(reasoning != nullptr);
  REQUIRE(reasoning->text.empty());
  REQUIRE(reasoning->native ==
          std::optional<schema::NativeMetadata>(
              Json{{"openai", {{"reasoningDetails", Json::array()}}}}));
  const auto *textPart = std::get_if<schema::TextPart>(&response.message.content[1]);
  REQUIRE(textPart != nullptr);
  REQUIRE(textPart->text == "I can't help with that.");
}

TEST_CASE("joins content and refusal deltas into ordinary assistant text", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"refusal", "No."}}),
      deltaChunk(Json{{"content", " Alternative."}}),
      deltaChunk(Json{{"refusal", " Still no."}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "No. Alternative. Still no.");
  REQUIRE(ofType<schema::TextStart>(response.events).size() == 1);
  REQUIRE(ofType<schema::TextEnd>(response.events).size() == 1);
}

TEST_CASE("parses and replays OpenAI-compatible reasoning fields", "[openai-chat]") {
  for (const std::string field : {"reasoning_content", "reasoning", "reasoning_text"}) {
    const std::string body = sseEvents({
        Json{{"choices", Json::array({Json{{"delta", Json{{field, "thinking"}}}}})}},
        Json{{"choices", Json::array({Json{{"delta", Json{{"content", "Hello"}}}}})}},
        Json{{"choices", Json::array({Json{{"delta", Json::object()}, {"finish_reason", "stop"}}})}},
    });
    auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
    REQUIRE(response.reasoning == "thinking");
    REQUIRE(response.text == "Hello");
    bool foundNative = false;
    for (const auto &part : response.message.content) {
      if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
        REQUIRE(reasoning->native ==
                std::optional<schema::NativeMetadata>(Json{{"openai", {{"reasoningField", field}}}}));
        foundNative = true;
      }
    }
    REQUIRE(foundNative);
    const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
    REQUIRE(replay["messages"] == Json::parse(
        R"([{"role": "assistant", "content": "Hello", ")" + field + R"(": "thinking"}])"));
  }
}

Json detailsEntry() {
  return Json::parse(R"([{"type":"reasoning.text","text":"thinking","signature":"signed","format":"anthropic-claude-v1","index":0}])");
}

TEST_CASE("does not replay reasoning details when the model declares another reasoning field", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("reasoning_content");
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  const Json details = detailsEntry();
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "thinking"},
               {"native", Json{{"openai", Json{{"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  input.model = selected;
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning_content": "thinking"}
  ])"));
}

TEST_CASE("keeps replayed reasoning details when the model declares reasoning_details", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("reasoning_details");
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  const Json details = detailsEntry();
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "thinking"},
               {"native", Json{{"openai", Json{{"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  input.model = selected;
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning_details": [{"type":"reasoning.text","text":"thinking","signature":"signed","format":"anthropic-claude-v1","index":0}]}
  ])"));
}

TEST_CASE("keeps replayed reasoning details when the model declares no reasoning field", "[openai-chat]") {
  const Json details = detailsEntry();
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "thinking"},
               {"native", Json{{"openai", Json{{"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  const Json body = compileBody(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning": "thinking",
     "reasoning_details": [{"type":"reasoning.text","text":"thinking","signature":"signed","format":"anthropic-claude-v1","index":0}]}
  ])"));
}

TEST_CASE("reports the cost the endpoint billed, which wins over the model's estimate", "[openai-chat]") {
  auto priced = testModel();
  schema::Cost cost;
  schema::ModalityCost textCost;
  schema::InputPrices inputPrice;
  inputPrice.price = 1;
  schema::OutputPrices outputPrice;
  outputPrice.price = 2;
  textCost.input = inputPrice;
  textCost.output = outputPrice;
  cost.text = textCost;
  priced.language->cost = cost;

  for (const bool billed : {true, false}) {
    Json usage = Json::parse(R"({"prompt_tokens": 5, "completion_tokens": 2})");
    if (billed) usage["cost"] = 0;
    const std::string body = sseEvents({
        deltaChunk(Json{{"content", "Hello"}}, "stop"),
        usageChunk(usage),
    });
    auto response = runGenerate(baseRequest(priced), fixedSse(body));
    REQUIRE(response);
    REQUIRE(response.value().usage.has_value());
    REQUIRE(response.value().usage->cost.has_value());
    if (billed) {
      REQUIRE(response.value().usage->cost->usd == 0);
      REQUIRE(response.value().usage->cost->source == schema::Usage::Cost::Source::provider);
    } else {
      REQUIRE(response.value().usage->cost->usd == 9.0 / 1'000'000.0);
      REQUIRE(response.value().usage->cost->source == schema::Usage::Cost::Source::estimate);
    }
  }
}

TEST_CASE("reads top-level reasoning tokens whether or not completion tokens include them", "[openai-chat]") {
  const auto generate = [](const Json &usage) {
    const std::string body = sseEvents({deltaChunk(Json{{"content", "Hi"}}, "stop"), usageChunk(usage)});
    auto response = runGenerate(baseRequest(testModel()), fixedSse(body));
    REQUIRE(response);
    REQUIRE(response.value().usage.has_value());
    return *response.value().usage;
  };
  const auto gemini = generate(
      Json{{"prompt_tokens", 7}, {"completion_tokens", 2}, {"total_tokens", 62}, {"reasoning_tokens", 53}});
  REQUIRE(gemini.outputTokens == std::optional<double>(55));
  REQUIRE(gemini.reasoningTokens == std::optional<double>(53));
  REQUIRE(gemini.totalTokens == std::optional<double>(62));
  const auto kimi = generate(
      Json{{"prompt_tokens", 96}, {"completion_tokens", 50}, {"total_tokens", 146}, {"reasoning_tokens", 35}});
  REQUIRE(kimi.outputTokens == std::optional<double>(50));
  REQUIRE(kimi.reasoningTokens == std::optional<double>(35));
  REQUIRE(kimi.totalTokens == std::optional<double>(146));
}

TEST_CASE("converts the GitHub Copilot billing beside usage to USD", "[openai-chat]") {
  Json chunk = usageChunk(Json{{"prompt_tokens", 5}, {"completion_tokens", 2}});
  chunk["copilot_usage"] = Json{{"total_nano_aiu", 4473525000LL}, {"token_details", Json::array()}};
  const std::string body = sseEvents({deltaChunk(Json{{"content", "Hello"}}, "stop"), chunk});
  auto response = runGenerate(baseRequest(testModel()), fixedSse(body));
  REQUIRE(response);
  REQUIRE(response.value().usage.has_value());
  REQUIRE(response.value().usage->inputTokens == std::optional<double>(5));
  REQUIRE(response.value().usage->outputTokens == std::optional<double>(2));
  REQUIRE(response.value().usage->cost.has_value());
  REQUIRE(response.value().usage->cost->usd == 0.04473525);
  REQUIRE(response.value().usage->cost->source == schema::Usage::Cost::Source::provider);
}

TEST_CASE("drops a malformed billed cost without failing the stream", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}, "stop"),
      usageChunk(Json{{"prompt_tokens", 5},
                      {"completion_tokens", 2},
                      {"cost", -1},
                      {"opencode", Json{{"allowance", "lots"}}}}),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello");
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->inputTokens == std::optional<double>(5));
  REQUIRE(response.usage->outputTokens == std::optional<double>(2));
  REQUIRE_FALSE(response.usage->cost.has_value());
}

TEST_CASE("uses the configured provider metadata namespace for reasoning and usage", "[openai-chat]") {
  auto selected = testModel();
  selected.language->api.host.metadataKey = "vendor";
  const Json details = Json::parse(R"([{"type":"reasoning.text","text":"thinking","signature":"signed"}])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", details}}}}})}},
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
      usageChunk(Json{{"prompt_tokens", 5}, {"completion_tokens", 2}, {"total_tokens", 7}}),
  });
  auto input = fixtureRequest();
  input.model = selected;
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  bool foundReasoning = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(
                  Json{{"vendor", Json{{"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}));
      foundReasoning = true;
    }
  REQUIRE(foundReasoning);
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->native ==
          std::optional<schema::NativeMetadata>(Json{
              {"vendor", Json{{"prompt_tokens", 5}, {"completion_tokens", 2}, {"total_tokens", 7}}}}));

  auto replayInput = requestWithMessages(schema::Message(response.message));
  replayInput.model = selected;
  const Json replay = compileBody(replayInput);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning": "thinking",
     "reasoning_details": [{"type":"reasoning.text","text":"thinking","signature":"signed"}]}
  ])"));
}

TEST_CASE("falls back to the selected provider for the metadata namespace", "[openai-chat]") {
  auto selected = testModel("deepseek-chat", "deepseek");
  selected.language->api.host.metadataKey.reset();
  selected.language->api.auth = route_auth::Authentication(route_auth::bearer("test"));
  selected.auth = auth_source::sourceOf(selected.language->api.auth);
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_content", "thinking"}}),
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
      usageChunk(Json{{"prompt_tokens", 5}, {"completion_tokens", 2}, {"total_tokens", 7}}),
  });
  auto input = fixtureRequest();
  input.model = selected;
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  bool foundReasoning = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"deepseek", Json{{"reasoningField", "reasoning_content"}}}}));
      foundReasoning = true;
    }
  REQUIRE(foundReasoning);
  REQUIRE(response.usage.has_value());
  REQUIRE(response.usage->native ==
          std::optional<schema::NativeMetadata>(Json{
              {"deepseek", Json{{"prompt_tokens", 5}, {"completion_tokens", 2}, {"total_tokens", 7}}}}));

  auto replayInput = requestWithMessages(schema::Message(response.message));
  replayInput.model = selected;
  const Json replay = compileBody(replayInput);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "reasoning_content": "thinking"}
  ])"));
}

TEST_CASE("parses and replays a configured custom reasoning field", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.reasoningField = std::string("vendor_reasoning");
  auto custom = testModel();
  custom.language->compatibility = compatibility;
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"vendor_reasoning", "thinking"}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"content", "Hello"}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json::object()}, {"finish_reason", "stop"}}})}},
  });
  auto input = fixtureRequest();
  input.model = custom;
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningField", "vendor_reasoning"}}}}));
      found = true;
    }
  REQUIRE(found);
  auto replayInput = requestWithMessages(schema::Message(response.message));
  replayInput.model = custom;
  const Json replay = compileBody(replayInput);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role": "assistant", "content": "Hello", "vendor_reasoning": "thinking"}
  ])"));
}

TEST_CASE("preserves and replays reasoning details alongside scalar reasoning", "[openai-chat]") {
  const Json details = Json::parse(R"([
    {"type":"reasoning.text","text":"thinking","format":"anthropic-claude-v1","index":0},
    {"type":"reasoning.encrypted","data":"opaque","format":"anthropic-claude-v1","index":1}
  ])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", Json::array({details[0]})}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", Json::array({details[1]})}}}}})}},
      Json{{"choices", Json::array({Json{
          {"delta", Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
              {"function", Json{{"name", "lookup"}, {"arguments", R"({"query":"weather"})"}}}}})}}},
          {"finish_reason", "tool_calls"}}})}},
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(
                  Json{{"openai", Json{{"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"][0] == Json::parse(R"({
    "role": "assistant",
    "content": null,
    "reasoning": "thinking",
    "reasoning_details": [
      {"type":"reasoning.text","text":"thinking","format":"anthropic-claude-v1","index":0},
      {"type":"reasoning.encrypted","data":"opaque","format":"anthropic-claude-v1","index":1}
    ],
    "tool_calls": [
      {"id":"call_1","type":"function","function":{"name":"lookup","arguments":"{\"query\":\"weather\"}"}}
    ]
  })"));
}

TEST_CASE("uses reasoning details as display fallback without inventing a scalar replay field", "[openai-chat]") {
  const Json details = Json::parse(R"([
    {"type":"reasoning.summary","summary":"thinking","format":"openai-responses-v1","index":0},
    {"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":1}
  ])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", Json::array({details[0]})}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", Json::array({details[1]})}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"content", "Hello"}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json::object()}, {"finish_reason", "stop"}}})}},
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningDetails", details}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_details":[
      {"type":"reasoning.summary","summary":"thinking","format":"openai-responses-v1","index":0},
      {"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":1}
    ]}
  ])"));
}

TEST_CASE("drops unknown reasoning details while using scalar display text", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.future","format":"provider-v2","state":{"opaque":true}}])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", details}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"content", "Hello"}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json::object()}, {"finish_reason", "stop"}}})}},
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{
                  {"reasoningField", "reasoning"}, {"reasoningDetails", Json::array()}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning":"thinking","reasoning_details":[]}
  ])"));
}

TEST_CASE("merges Kimi summary deltas by index and replays details without the streaming index", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_content", "Let me"}}),
      deltaChunk(Json{{"reasoning_content", " think"}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 0}, {"type", "summary"}, {"summary", "Plan"}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 0}, {"type", "summary"}, {"summary", " tools"}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 1}, {"type", "encrypted"}, {"encrypted", "opaque"}}})}}),
      toolChunk(toolEntry(0, "call_1", "get_time", "{}")),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "Let me think");
  const Json stored = Json::parse(R"([
    {"index":0,"type":"summary","summary":"Plan tools"},
    {"index":1,"type":"encrypted","encrypted":"opaque"}
  ])");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{
                  {"reasoningField", "reasoning_content"}, {"reasoningDetails", stored}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"][0] == Json::parse(R"({
    "role":"assistant","content":null,
    "tool_calls":[{"id":"call_1","type":"function","function":{"name":"get_time","arguments":"{}"}}],
    "reasoning_content":"Let me think",
    "reasoning_details":[
      {"type":"summary","summary":"Plan tools"},
      {"type":"encrypted","encrypted":"opaque"}
    ]
  })"));
}

TEST_CASE("displays Kimi summaries and replays reasoning_content when no scalar reasoning streams", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 0}, {"type", "summary"}, {"summary", "Plan"}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 0}, {"type", "summary"}, {"summary", " tools"}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"index", 1}, {"type", "encrypted"}, {"encrypted", "opaque"}}})}}),
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "Plan tools");
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_content":"Plan tools",
     "reasoning_details":[
       {"type":"summary","summary":"Plan tools"},
       {"type":"encrypted","encrypted":"opaque"}
     ]}
  ])"));
}

TEST_CASE("strips the streaming index from previously stored Kimi details", "[openai-chat]") {
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "thinking"},
               {"native", Json{{"openai", Json{
                   {"reasoningField", "reasoning_content"},
                   {"reasoningDetails", Json::parse(R"([
                     {"index":0,"type":"summary","summary":"thinking"},
                     {"index":1,"type":"encrypted","encrypted":"opaque"}
                   ])")}}}}}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  const Json replay = compileBody(input);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_content":"thinking",
     "reasoning_details":[
       {"type":"summary","summary":"thinking"},
       {"type":"encrypted","encrypted":"opaque"}
     ]}
  ])"));
}

TEST_CASE("merges consecutive OpenRouter summary deltas and replays them unmodified", "[openai-chat]") {
  const Json merged = Json::parse(R"([
    {"type":"reasoning.summary","summary":"Plan tools","format":"openai-responses-v1","index":0},
    {"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":0}
  ])");
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"type", "reasoning.summary"}, {"summary", "Plan"}, {"format", "openai-responses-v1"}, {"index", 0}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({Json{{"type", "reasoning.summary"}, {"summary", " tools"}, {"format", "openai-responses-v1"}, {"index", 0}}})}}),
      deltaChunk(Json{{"reasoning_details", Json::array({merged[1]})}}),
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "Plan tools");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningDetails", merged}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_details":[
      {"type":"reasoning.summary","summary":"Plan tools","format":"openai-responses-v1","index":0},
      {"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":0}
    ]}
  ])"));
}

TEST_CASE("uses scalar display text for signature-only reasoning details", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.text","signature":"signed","format":"provider-v2","index":0}])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", details}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json{{"content", "Hello"}}}}})}},
      Json{{"choices", Json::array({Json{{"delta", Json::object()}, {"finish_reason", "stop"}}})}},
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{
                  {"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}));
      found = true;
    }
  REQUIRE(found);
}

TEST_CASE("preserves scalar reasoning after content starts in one lifecycle", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.text","text":"detail","format":"unknown","index":0}])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", details}}}}})}},
      deltaChunk(Json{{"content", "Hello"}}),
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "scalar"}}}}})}},
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "detailscalar");
  REQUIRE(ofType<schema::ReasoningStart>(response.events).size() == 1);
  REQUIRE(ofType<schema::ReasoningEnd>(response.events).size() == 1);
  std::vector<schema::ReasoningPart> reasoning;
  for (const auto &part : response.message.content)
    if (const auto *value = std::get_if<schema::ReasoningPart>(&part)) reasoning.push_back(*value);
  REQUIRE(reasoning.size() == 1);
  REQUIRE(reasoning[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{
              {"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}));
}

TEST_CASE("keeps one reasoning lifecycle across many content chunks", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.text","text":"thinking","format":"anthropic-claude-v1","index":0}])");
  std::vector<Json> chunks = {
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", details}}}}})}}};
  std::string expectedText;
  for (int i = 0; i < 25; ++i) {
    expectedText += "chunk-" + std::to_string(i) + " ";
    chunks.push_back(deltaChunk(Json{{"content", "chunk-" + std::to_string(i) + " "}}));
  }
  chunks.push_back(deltaChunk(Json::object(), "stop"));
  std::string body;
  for (const auto &chunk : chunks) body += "data: " + chunk.dump() + "\n\n";
  body += "data: [DONE]\n\n";
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "thinking");
  REQUIRE(response.text == expectedText);
  REQUIRE(ofType<schema::ReasoningStart>(response.events).size() == 1);
  REQUIRE(ofType<schema::ReasoningEnd>(response.events).size() == 1);
  std::vector<schema::ReasoningPart> reasoning;
  for (const auto &part : response.message.content)
    if (const auto *value = std::get_if<schema::ReasoningPart>(&part)) reasoning.push_back(*value);
  REQUIRE(reasoning.size() == 1);
  REQUIRE(reasoning[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{
              {"reasoningField", "reasoning"}, {"reasoningDetails", details}}}}));
}

TEST_CASE("preserves an explicitly empty reasoning details array", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_details", Json::array()}}),
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "");
  bool found = false;
  for (const auto &part : response.message.content)
    if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
      REQUIRE(reasoning->native ==
              std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningDetails", Json::array()}}}}));
      found = true;
    }
  REQUIRE(found);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_details":[]}
  ])"));
}

TEST_CASE("attaches signature-only details that arrive after content", "[openai-chat]") {
  const Json details = Json::parse(R"([
    {"type":"reasoning.text","text":"thinking","format":"anthropic-claude-v1","index":0},
    {"type":"reasoning.text","signature":"signed","format":"anthropic-claude-v1","index":0}
  ])");
  const Json merged = Json::parse(R"([
    {"type":"reasoning.text","text":"thinking","signature":"signed","format":"anthropic-claude-v1","index":0}
  ])");
  const std::string body = sseEvents({
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning", "thinking"}, {"reasoning_details", Json::array({details[0]})}}}}})}},
      deltaChunk(Json{{"content", "Hello"}}),
      Json{{"choices", Json::array({Json{{"delta", Json{{"reasoning_details", Json::array({details[1]})}}}}})}},
      deltaChunk(Json::object(), "stop"),
  });
  auto service = client::textOperations(executor::Interface{fixedSse(body)});
  auto stream = service.stream(text::request(fixtureRequest()), {});
  std::vector<schema::StreamEvent> events;
  std::vector<std::optional<schema::NativeMetadata>> publishedEndMetadata;
  while (true) {
    auto item = runAwaitable(stream.next());
    REQUIRE(item);
    if (!item->has_value()) break;
    if (const auto *end = std::get_if<schema::ReasoningEnd>(&**item))
      publishedEndMetadata.push_back(end->native);
    events.push_back(std::move(**item));
  }
  schema::ResponseState state = schema::ResponseFold::empty();
  for (const auto &event : events) schema::ResponseFold::reduce(state, event);
  auto completed = schema::ResponseFold::complete(state);
  REQUIRE(completed);
  REQUIRE(schema::reasoning(completed->message) == "thinking");
  std::vector<schema::ReasoningPart> reasoning;
  for (const auto &part : completed->message.content)
    if (const auto *value = std::get_if<schema::ReasoningPart>(&part)) reasoning.push_back(*value);
  REQUIRE(reasoning.size() == 1);
  REQUIRE(reasoning[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{
              {"reasoningField", "reasoning"}, {"reasoningDetails", merged}}}}));
  REQUIRE(ofType<schema::ReasoningStart>(events).size() == 1);
  REQUIRE(ofType<schema::ReasoningDelta>(events).size() == 1);
  REQUIRE(ofType<schema::ReasoningEnd>(events).size() == 1);
  REQUIRE(publishedEndMetadata == std::vector<std::optional<schema::NativeMetadata>>{
      std::optional<schema::NativeMetadata>(Json{{"openai", Json{
          {"reasoningField", "reasoning"}, {"reasoningDetails", merged}}}})});
  auto indexOf = [&](auto tag) -> long {
    for (std::size_t i = 0; i < events.size(); ++i)
      if (tag(events[i])) return static_cast<long>(i);
    return -1;
  };
  auto isStart = [](const schema::StreamEvent &e) { return std::holds_alternative<schema::ReasoningStart>(e); };
  auto isTextStart = [](const schema::StreamEvent &e) { return std::holds_alternative<schema::TextStart>(e); };
  auto isEnd = [](const schema::StreamEvent &e) { return std::holds_alternative<schema::ReasoningEnd>(e); };
  REQUIRE(indexOf(isStart) < indexOf(isTextStart));
  REQUIRE(indexOf(isEnd) > indexOf(isTextStart));

  const Json replay = compileBody(requestWithMessages(schema::Message(completed->message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning":"thinking","reasoning_details":[
      {"type":"reasoning.text","text":"thinking","signature":"signed","format":"anthropic-claude-v1","index":0}
    ]}
  ])"));
}

TEST_CASE("preserves metadata-only reasoning arriving after the finish reason", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":0}])");
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "stop"),
      deltaChunk(Json{{"reasoning_details", details}}),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.message.content.size() == 2);
  const auto *textPart = std::get_if<schema::TextPart>(&response.message.content[0]);
  REQUIRE(textPart != nullptr);
  REQUIRE(textPart->text == "Hello");
  const auto *reasoning = std::get_if<schema::ReasoningPart>(&response.message.content[1]);
  REQUIRE(reasoning != nullptr);
  REQUIRE(reasoning->text.empty());
  REQUIRE(reasoning->native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningDetails", details}}}}));
  REQUIRE(ofType<schema::ReasoningStart>(response.events).size() == 1);
  REQUIRE(ofType<schema::ReasoningEnd>(response.events).size() == 1);
  const Json replay = compileBody(requestWithMessages(schema::Message(response.message)));
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_details":[
      {"type":"reasoning.encrypted","data":"opaque","format":"openai-responses-v1","index":0}
    ]}
  ])"));
}

TEST_CASE("flushes details-only display reasoning when the stream ends", "[openai-chat]") {
  const Json details = Json::parse(R"([{"type":"reasoning.summary","summary":"summary","format":"openai-responses-v1","index":0}])");
  const std::string body = sseEvents({
      deltaChunk(Json{{"reasoning_details", details}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.reasoning == "summary");
  REQUIRE(response.message.content.size() == 1);
  const auto *reasoning = std::get_if<schema::ReasoningPart>(&response.message.content[0]);
  REQUIRE(reasoning != nullptr);
  REQUIRE(reasoning->text == "summary");
  REQUIRE(reasoning->native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"reasoningDetails", details}}}}));
}

TEST_CASE("replays details from multiple reasoning parts in order", "[openai-chat]") {
  const Json first = Json::parse(R"({"type":"reasoning.text","text":"first","signature":"signed-0","index":0})");
  const Json second = Json::parse(R"({"type":"reasoning.text","text":"second","signature":"signed-1","index":1})");
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "first"},
               {"native", Json{{"openai", Json{{"reasoningDetails", Json::array({first})}}}}}},
          Json{{"type", "reasoning"}, {"text", "second"},
               {"native", Json{{"openai", Json{{"reasoningField", "reasoning"},
                                                {"reasoningDetails", Json::array({second})}}}}}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  const Json replay = compileBody(input);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning":"firstsecond","reasoning_details":[
      {"type":"reasoning.text","text":"first","signature":"signed-0","index":0},
      {"type":"reasoning.text","text":"second","signature":"signed-1","index":1}
    ]}
  ])"));
}

TEST_CASE("retains scalar replay for mixed structured reasoning parts", "[openai-chat]") {
  const Json detail = Json::parse(R"({"type":"reasoning.encrypted","data":"opaque","index":0})");
  auto input = requestWithMessages({
      schema::makeAssistant(Json::array({
          Json{{"type", "reasoning"}, {"text", "A"},
               {"native", Json{{"openai", Json{{"reasoningDetails", Json::array({detail})}}}}}},
          Json{{"type", "reasoning"}, {"text", "B"}},
          Json{{"type", "text"}, {"text", "Hello"}},
      })),
  });
  const Json replay = compileBody(input);
  REQUIRE(replay["messages"] == Json::parse(R"([
    {"role":"assistant","content":"Hello","reasoning_content":"AB","reasoning_details":[
      {"type":"reasoning.encrypted","data":"opaque","index":0}
    ]}
  ])"));
}

TEST_CASE("assembles streamed tool call input", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"},
                      {"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
                          {"function", Json{{"name", "lookup"}, {"arguments", R"({"query")"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
          {"function", Json{{"arguments", R"(:"weather"})"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.events.size() == 6);
  const auto *start = std::get_if<schema::ToolInputStart>(&response.events[0]);
  REQUIRE(start != nullptr);
  REQUIRE(start->id == "call_1");
  REQUIRE(start->name == "lookup");
  REQUIRE_FALSE(start->native.has_value());
  const auto *d1 = std::get_if<schema::ToolInputDelta>(&response.events[1]);
  REQUIRE(d1 != nullptr);
  REQUIRE(d1->text == R"({"query")");
  REQUIRE(d1->input == std::optional<Json>(Json::object()));
  const auto *d2 = std::get_if<schema::ToolInputDelta>(&response.events[2]);
  REQUIRE(d2 != nullptr);
  REQUIRE(d2->text == R"(:"weather"})");
  REQUIRE(d2->input == std::optional<Json>(Json{{"query", "weather"}}));
  const auto *end = std::get_if<schema::ToolInputEnd>(&response.events[3]);
  REQUIRE(end != nullptr);
  REQUIRE(end->id == "call_1");
  REQUIRE(end->name == "lookup");
  const auto *call = std::get_if<schema::ToolCall>(&response.events[4]);
  REQUIRE(call != nullptr);
  REQUIRE(call->id == "call_1");
  REQUIRE(call->input == Json{{"query", "weather"}});
  REQUIRE_FALSE(call->native.has_value());
  const auto *finish = std::get_if<schema::Finish>(&response.events[5]);
  REQUIRE(finish != nullptr);
  REQUIRE(finish->reason == schema::FinishReason::tool_calls);
  REQUIRE(finish->raw == std::optional<std::string>("tool_calls"));
  REQUIRE_FALSE(finish->usage.has_value());
}

TEST_CASE("preserves Gemini thought signatures on streamed parallel tool calls", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"}, {"tool_calls", Json::array({Json{
          {"extra_content", Json{{"google", {{"thought_signature", "sig_1"}}}}},
          {"id", "call_1"}, {"type", "function"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"city":"Paris"})"}}}}})}}),
      deltaChunk(Json{{"role", "assistant"}, {"tool_calls", Json::array({Json{
          {"id", "call_2"}, {"type", "function"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"city":"Tokyo"})"}}}}})}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  const auto calls = ofType<schema::ToolCall>(response.events);
  REQUIRE(calls.size() == 2);
  REQUIRE(calls[0].id == "call_1");
  REQUIRE(calls[0].input == Json{{"city", "Paris"}});
  REQUIRE(calls[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"extraContent",
              Json{{"google", {{"thought_signature", "sig_1"}}}}}}}}));
  REQUIRE(calls[1].id == "call_2");
  REQUIRE(calls[1].input == Json{{"city", "Tokyo"}});
  REQUIRE_FALSE(calls[1].native.has_value());
}

TEST_CASE("keeps parallel calls apart when each new id reuses index 0 (#71658)", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_paris"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"city":"Paris"})"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_london"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"city":")"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
          {"function", Json{{"arguments", R"(London"})"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  const auto calls = ofType<schema::ToolCall>(response.events);
  REQUIRE(calls.size() == 2);
  REQUIRE(calls[0].id == "call_paris");
  REQUIRE(calls[0].input == Json{{"city", "Paris"}});
  REQUIRE(calls[1].id == "call_london");
  REQUIRE(calls[1].input == Json{{"city", "London"}});
}

TEST_CASE("keeps extra content that arrives before the tool identity", "[openai-chat]") {
  const Json signature = Json{{"google", {{"thought_signature", "sig_1"}}}};
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"extra_content", signature},
          {"function", Json{{"arguments", "{"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"name", "lookup"}, {"arguments", "}"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  const auto calls = ofType<schema::ToolCall>(response.events);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"openai", Json{{"extraContent", signature}}}}));
}

TEST_CASE("does not finalize streamed tool calls when content is filtered", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"query":"weather")"}}}}})}}),
      deltaChunk(Json::object(), "content_filter"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.events.size() == 3);
  const auto *start = std::get_if<schema::ToolInputStart>(&response.events[0]);
  REQUIRE(start != nullptr);
  REQUIRE(start->id == "call_1");
  const auto *delta = std::get_if<schema::ToolInputDelta>(&response.events[1]);
  REQUIRE(delta != nullptr);
  REQUIRE(delta->text == R"({"query":"weather")");
  const auto *finish = std::get_if<schema::Finish>(&response.events[2]);
  REQUIRE(finish != nullptr);
  REQUIRE(finish->reason == schema::FinishReason::content_filter);
  REQUIRE(finish->raw == std::optional<std::string>("content_filter"));
  REQUIRE(response.toolCalls.empty());

  const std::string missingBody = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_2"},
          {"function", Json{{"arguments", "{}"}}}}})}}),
      deltaChunk(Json::object(), "content_filter"),
  });
  auto missing = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(missingBody))));
  REQUIRE(missing.finish.reason == schema::FinishReason::content_filter);
  REQUIRE(missing.finish.raw == std::optional<std::string>("content_filter"));
  REQUIRE(missing.toolCalls.empty());
}

TEST_CASE("does not finalize streamed tool calls when output is truncated", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"name", "lookup"}, {"arguments", R"({"query":"weather"})"}}}}})}}),
      deltaChunk(Json::object(), "length"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.events.size() == 3);
  REQUIRE(std::holds_alternative<schema::ToolInputStart>(response.events[0]));
  const auto *delta = std::get_if<schema::ToolInputDelta>(&response.events[1]);
  REQUIRE(delta != nullptr);
  REQUIRE(delta->text == R"({"query":"weather"})");
  const auto *finish = std::get_if<schema::Finish>(&response.events[2]);
  REQUIRE(finish != nullptr);
  REQUIRE(finish->reason == schema::FinishReason::length);
  REQUIRE(finish->raw == std::optional<std::string>("length"));
  REQUIRE(response.toolCalls.empty());

  const std::string missingBody = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_2"},
          {"function", Json{{"arguments", "{}"}}}}})}}),
      deltaChunk(Json::object(), "length"),
  });
  auto missing = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(missingBody))));
  REQUIRE(missing.finish.reason == schema::FinishReason::length);
  REQUIRE(missing.toolCalls.empty());
}

TEST_CASE("maps unknown finish reasons to unknown and keeps the raw value", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"content", "Hello"}}),
      deltaChunk(Json::object(), "future_reason"),
  });
  auto response = okResponse(runAwaitable(generateResponse(fixtureRequest(), fixedSse(body))));
  REQUIRE(response.text == "Hello");
  REQUIRE(response.finish.reason == schema::FinishReason::unknown);
  REQUIRE(response.finish.raw == std::optional<std::string>("future_reason"));
}

TEST_CASE("ignores empty identity fields on later tool call deltas", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"name", "lookup"}, {"arguments", "{"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", ""},
          {"function", Json{{"name", ""}, {"arguments", R"("query":"weather"})"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.toolCalls.size() == 1);
  REQUIRE(response.toolCalls[0].id == "call_1");
  REQUIRE(response.toolCalls[0].name == "lookup");
  REQUIRE(response.toolCalls[0].input == Json{{"query", "weather"}});
}

TEST_CASE("buffers tool call deltas until the function name arrives", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"arguments", "{"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
          {"function", Json{{"name", "lookup"}, {"arguments", R"("query":)"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
          {"function", Json{{"arguments", R"("weather"})"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.toolCalls.size() == 1);
  REQUIRE(response.toolCalls[0].id == "call_1");
  REQUIRE(response.toolCalls[0].name == "lookup");
  REQUIRE(response.toolCalls[0].input == Json{{"query", "weather"}});
}

TEST_CASE("fails when a buffered tool call never receives a function name", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
          {"function", Json{{"arguments", "{}"}}}}})}}),
      deltaChunk(Json::object(), "tool_calls"),
  });
  auto input = fixtureRequest();
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto result = runGenerate(input, fixedSse(body));
  REQUIRE_FALSE(result);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error().reason));
  const auto &reason = std::get<schema::InvalidOutput>(result.error().reason);
  REQUIRE(reason.message.find("OpenAI Chat tool call delta is missing id or name") != std::string::npos);
  const Json eventBody = Json::parse(reason.body.value_or("null"));
  requireMatches(eventBody, Json::parse(R"({"choices":[{"finish_reason":"tool_calls"}]})"));
}

TEST_CASE("finalizes a streamed tool call when the provider ends without a finish reason", "[openai-chat]") {
  schema::LanguageModelCompatibility compatibility;
  compatibility.requireFinishReason = false;
  auto selected = testModel();
  selected.language->compatibility = compatibility;
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"},
                      {"tool_calls", Json::array({Json{{"index", 0}, {"id", "call_1"},
                          {"function", Json{{"name", "lookup"}, {"arguments", R"({"query")"}}}}})}}),
      deltaChunk(Json{{"tool_calls", Json::array({Json{{"index", 0},
          {"function", Json{{"arguments", R"(:"weather"})"}}}}})}}),
  });
  auto input = fixtureRequest();
  input.model = selected;
  input.tools.push_back(text::ToolInput(definition("lookup")));
  auto response = okResponse(runAwaitable(generateResponse(input, fixedSse(body))));
  REQUIRE(response.events.size() == 6);
  REQUIRE(std::holds_alternative<schema::ToolInputStart>(response.events[0]));
  const auto *d1 = std::get_if<schema::ToolInputDelta>(&response.events[1]);
  REQUIRE(d1 != nullptr);
  REQUIRE(d1->text == R"({"query")");
  REQUIRE(d1->input == std::optional<Json>(Json::object()));
  const auto *d2 = std::get_if<schema::ToolInputDelta>(&response.events[2]);
  REQUIRE(d2 != nullptr);
  REQUIRE(d2->input == std::optional<Json>(Json{{"query", "weather"}}));
  REQUIRE(std::holds_alternative<schema::ToolInputEnd>(response.events[3]));
  const auto *call = std::get_if<schema::ToolCall>(&response.events[4]);
  REQUIRE(call != nullptr);
  REQUIRE(call->input == Json{{"query", "weather"}});
  const auto *finish = std::get_if<schema::Finish>(&response.events[5]);
  REQUIRE(finish != nullptr);
  REQUIRE(finish->reason == schema::FinishReason::tool_calls);
  REQUIRE_FALSE(finish->raw.has_value());
}

TEST_CASE("fails on malformed stream events", "[openai-chat]") {
  const std::string body = sseEvents({deltaChunk(Json{{"content", 123}})});
  auto result = runGenerate(fixtureRequest(), fixedSse(body));
  REQUIRE_FALSE(result);
  REQUIRE(result.error().message().find("Invalid openai/chat-completions stream event") != std::string::npos);
}

executor::Execute truncatedSse(std::vector<std::string> frames, schema::Network failureReason) {
  return [frames = std::move(frames), failureReason = std::move(failureReason)](
             const executor::HttpRequest &request, const executor::HttpMiddleware &,
             const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    auto index = std::make_shared<std::size_t>(0);
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = executor::ByteStream([frames, failureReason, index]() -> asio::awaitable<executor::ByteStream::Item> {
      if (*index < frames.size())
        co_return executor::ByteStream::Item::ok(frames[(*index)++]);
      co_return executor::ByteStream::Item::err(
          schema::AIError{schema::AIErrorReason{failureReason}, std::nullopt});
    });
    co_return ResponseResult::ok(std::move(response));
  };
}

schema::Network readFailure(const std::string &message, const std::string &code) {
  schema::Network out;
  out.message = message;
  out.code = code;
  out.transport = schema::TransportType::http;
  out.operation = schema::TransportOperation::read;
  out.url = "https://api.openai.test/v1/chat/completions";
  return out;
}

TEST_CASE("surfaces transport errors that occur mid-stream", "[openai-chat]") {
  const std::string frame = "data: " + deltaChunk(Json{{"role", "assistant"}, {"content", "Hello"}}).dump() + "\n\n";
  auto execute = truncatedSse({frame}, readFailure(
      "Connection lost while reading the response: ECONNRESET: socket closed unexpectedly", "ECONNRESET"));
  auto service = client::textOperations(executor::Interface{execute});
  auto stream = service.stream(text::request(fixtureRequest()), {});
  std::vector<schema::StreamEvent> events;
  std::optional<schema::AIError> error;
  while (true) {
    auto item = runAwaitable(stream.next());
    if (!item) {
      error = std::move(item).error();
      break;
    }
    if (!item->has_value()) break;
    events.push_back(std::move(**item));
  }
  bool sawTextDelta = false;
  for (const auto &event : events)
    if (std::holds_alternative<schema::TextDelta>(event)) sawTextDelta = true;
  REQUIRE(sawTextDelta);
  REQUIRE(error.has_value());
  REQUIRE(error->message() == "Connection lost while reading the response: ECONNRESET: socket closed unexpectedly");
  const auto *network = std::get_if<schema::Network>(&error->reason);
  REQUIRE(network != nullptr);
  REQUIRE(network->transport == schema::TransportType::http);
  REQUIRE(network->operation == schema::TransportOperation::read);
  REQUIRE(network->code == std::optional<std::string>("ECONNRESET"));
  REQUIRE(network->url == std::optional<std::string>("https://api.openai.test/v1/chat/completions"));
}

TEST_CASE("surfaces transport errors before the first stream frame", "[openai-chat]") {
  auto execute = truncatedSse({}, readFailure(
      "Connection lost while reading the response: ECONNRESET: socket closed before output", "ECONNRESET"));
  auto result = runGenerate(fixtureRequest(), execute);
  REQUIRE_FALSE(result);
  REQUIRE(result.error().message() ==
          "Connection lost while reading the response: ECONNRESET: socket closed before output");
  const auto *network = std::get_if<schema::Network>(&result.error().reason);
  REQUIRE(network != nullptr);
  REQUIRE(network->transport == schema::TransportType::http);
  REQUIRE(network->operation == schema::TransportOperation::read);
  REQUIRE(network->code == std::optional<std::string>("ECONNRESET"));
}

TEST_CASE("fails HTTP provider errors before stream parsing", "[openai-chat]") {
  auto execute = fixedHttp(R"({"error":{"message":"Bad request","type":"invalid_request_error"}})", 400,
                           "application/json");
  auto result = runGenerate(fixtureRequest(), execute);
  REQUIRE_FALSE(result);
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(result.error().reason));
  REQUIRE(result.error().message() == "Bad request");
}


TEST_CASE("sends no default reasoning_effort to a bundled model whose catalog marks reasoning unsupported", "[openai-chat]") {
  auto settings = openaiSettings();
  auto built = lazycode::ai::providers::openai::openai(settings);
  REQUIRE(built);
  auto selected = built.value().language("gpt-5-search-api");
  REQUIRE(selected);
  REQUIRE(selected.value().language->capabilities.has_value());
  REQUIRE(selected.value().language->capabilities->reasoning.has_value());
  REQUIRE(selected.value().language->capabilities->reasoning->supported == false);
  text::RequestInput input;
  input.model = selected.value();
  input.prompt = Json("Latest news?");
  const Json body = compileBody(input);
  REQUIRE_FALSE(body.contains("reasoning_effort"));
}

TEST_CASE("short-circuits the upstream stream when the consumer takes a prefix", "[openai-chat]") {
  const std::string body = sseEvents({
      deltaChunk(Json{{"role", "assistant"}, {"content", "Hello"}}),
      deltaChunk(Json{{"content", " world"}}),
      deltaChunk(Json::object(), "stop"),
  });
  auto service = client::textOperations(executor::Interface{fixedSse(body)});
  auto stream = service.stream(text::request(fixtureRequest()), {});
  auto first = runAwaitable(stream.next());
  REQUIRE(first);
  REQUIRE(first->has_value());
  REQUIRE(std::holds_alternative<schema::TextStart>(**first));
}

TEST_CASE("emits standalone system messages when capabilities.systemUpdates is true to preserve prompt-cache prefix", "[openai-chat]") {
  auto deepseekModel = testModel();
  schema::Capabilities capabilities;
  capabilities.systemUpdates = true;
  deepseekModel.language->capabilities = capabilities;
  auto request1 = requestWithMessages(schema::makeUser(Json("Before.")));
  request1.model = deepseekModel;
  const Json step1 = compileBody(request1);
  auto request2 = requestWithMessages({
      schema::makeUser(Json("Before.")),
      schema::makeSystem(Json("New instructions.")),
      schema::makeAssistant(Json("After.")),
  });
  request2.model = deepseekModel;
  const Json step2 = compileBody(request2);
  REQUIRE(step2["messages"][0] == step1["messages"][0]);
  REQUIRE(step2["messages"] == Json::parse(R"([
    {"role":"user","content":"Before."},
    {"role":"system","content":"New instructions."},
    {"role":"assistant","content":"After."}
  ])"));
}

TEST_CASE("defers mid-conversation system updates across pending tool calls", "[openai-chat]") {
  auto deepseekModel = testModel("deepseek-v4.1-flash");
  schema::Capabilities capabilities;
  capabilities.systemUpdates = true;
  deepseekModel.language->capabilities = capabilities;
  schema::ToolCallPart call;
  call.id = "call_1";
  call.name = "read";
  call.input = Json{{"path", "a.ts"}};
  auto input = requestWithMessages({
      schema::makeUser(Json("Check file")),
      assistantCalls({call}),
      schema::makeSystem(Json("Background reminder.")),
      schema::makeTool({toolPart("call_1", "read", Json("ok"))}),
  });
  input.model = deepseekModel;
  const Json body = compileBody(input);
  std::vector<std::string> roles;
  for (const auto &message : body["messages"]) roles.push_back(message["role"].get<std::string>());
  REQUIRE(roles == std::vector<std::string>{"user", "assistant", "tool", "system"});
}
