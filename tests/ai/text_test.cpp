#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "schema/codec.hpp"
#include "request_eq.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

using lazycode::test::sameRequest;

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace openai_chat = lazycode::ai::protocols::openai_chat;
namespace provider = lazycode::ai::provider;
namespace route = lazycode::ai::route;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

model::Model languageModel() {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.wire = std::make_shared<api::LanguageWire>();
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "fake-model";
  out.provider = "fake";
  out.language = model::LanguageFields{.api = value};
  return out;
}

text::RequestInput input() {
  text::RequestInput out;
  out.model = languageModel();
  return out;
}

}  // namespace

TEST_CASE("normalizes recursive tool namespaces", "[text]") {
  auto request_input = input();
  request_input.prompt = Json("Hello");
  request_input.tools = {Json::parse(R"({
    "type": "namespace",
    "name": "crm",
    "description": "Customer management",
    "tools": [
      {"name": "lookup", "description": "Look up a customer", "inputSchema": {"type": "object"}},
      {"type": "namespace", "name": "orders",
       "tools": [{"name": "list", "description": "List orders", "inputSchema": {"type": "object"}}]}
    ]
  })")};
  const auto request = text::request(request_input);

  REQUIRE(request.tools.size() == 1);
  const auto &space = std::get<std::shared_ptr<schema::ToolNamespace>>(request.tools[0]);
  REQUIRE(space->type == "namespace");
  REQUIRE(space->name == "crm");
  REQUIRE(space->description == std::optional<std::string>("Customer management"));
  REQUIRE(space->tools.size() == 2);
  REQUIRE(std::get<schema::ToolDefinition>(space->tools[0]).name == "lookup");
  const auto &orders = std::get<std::shared_ptr<schema::ToolNamespace>>(space->tools[1]);
  REQUIRE(orders->name == "orders");
  REQUIRE(!orders->description);
  REQUIRE(std::get<schema::ToolDefinition>(orders->tools[0]).name == "list");

  const auto encoded = lazycode::schema::encode(request.tools[0]);
  REQUIRE(lazycode::schema::encode(lazycode::schema::decodeSync<schema::ToolEntry>(encoded)) == encoded);
}

TEST_CASE("normalizes ergonomic input into a plain request", "[text]") {
  auto request_input = input();
  request_input.system = Json("You are concise.");
  request_input.prompt = Json("Say hello.");
  const auto request = text::request(request_input);

  REQUIRE(request.model.kind == api::Kind::language);
  REQUIRE(request.messages.size() == 1);
  REQUIRE(std::holds_alternative<schema::UserMessage>(request.messages[0]));
  REQUIRE(request.system == std::vector<schema::SystemPart>{schema::SystemPart{.text = "You are concise."}});
  REQUIRE(std::get<schema::UserMessage>(request.messages[0]).content ==
          std::vector<std::variant<schema::TextPart, schema::MediaPart>>{schema::TextPart{.text = "Say hello."}});
  REQUIRE(!request.maxTokens);
  REQUIRE(request.tools.empty());
}

TEST_CASE("edits requests with a spread or by passing them back to ai.request", "[text]") {
  auto request_input = input();
  request_input.prompt = Json("Say hello.");
  const auto base = text::request(request_input);

  auto updated = base;
  updated.maxTokens = 20;
  updated.messages.push_back(schema::assistant("Hi."));

  REQUIRE(updated.model.id == base.model.id);
  REQUIRE(updated.model.provider == base.model.provider);
  REQUIRE(updated.maxTokens == std::optional<double>(20));
  REQUIRE(schema::role(updated.messages[0]) == "user");
  REQUIRE(schema::role(updated.messages[1]) == "assistant");
  REQUIRE(sameRequest(text::request(updated), updated));
  REQUIRE(text::request(updated).messages[1] == updated.messages[1]);

  auto prompted = updated;
  prompted.system = std::vector<schema::SystemPart>{schema::SystemPart{.text = "Be brief."}};
  prompted.messages.push_back(schema::user("Again."));
  const auto normalized = text::request(prompted);
  REQUIRE(normalized.system == std::vector<schema::SystemPart>{schema::SystemPart{.text = "Be brief."}});
  REQUIRE(normalized.messages.size() == 3);
  REQUIRE(schema::role(normalized.messages[2]) == "user");
}

TEST_CASE("lists the portable knobs", "[text]") {
  const std::vector<std::string_view> expected = {
      "maxTokens",      "temperature", "topP",     "topK",
      "frequencyPenalty", "presencePenalty", "seed", "stop",
  };
  const std::vector<std::string_view> actual(schema::GenerationOptions::fields.begin(),
                                             schema::GenerationOptions::fields.end());
  REQUIRE(actual == expected);
}

TEST_CASE("keeps request options separate from route defaults", "[text]") {
  model::Model value = languageModel();
  schema::RequestOptions options;
  options.maxTokens = 100;
  options.temperature = 1;
  options.native = schema::NativeOptions{{"store", false}, {"metadata", {{"model", true}}}};
  schema::HttpOptions http;
  http.body = Json{{"metadata", {{"model", true}}}};
  http.headers = std::map<std::string, std::string>{{"x-shared", "model"}};
  http.query = std::map<std::string, std::string>{{"model", "1"}};
  options.http = http;
  value.language->options = options;

  auto request_input = input();
  request_input.model = value;
  request_input.prompt = Json("Say hello.");
  request_input.temperature = 0;
  request_input.native = schema::NativeOptions{{"store", true}, {"metadata", {{"request", true}}}};
  schema::RequestHttpOptions request_http;
  request_http.headers = std::map<std::string, std::string>{{"x-shared", "request"}};
  request_http.body = Json{{"metadata", {{"request", true}}}};
  request_http.query = std::map<std::string, std::string>{{"request", "1"}};
  request_input.http = request_http;

  const auto request = text::request(request_input);
  REQUIRE(request.temperature == std::optional<double>(0));
  REQUIRE(!request.maxTokens);
  REQUIRE(request.native == std::optional<schema::NativeOptions>(
                               schema::NativeOptions{{"store", true}, {"metadata", {{"request", true}}}}));
  REQUIRE(request.http == std::optional<schema::RequestHttpOptions>(request_http));
}

TEST_CASE("carries model defaults and compatibility through route model selection", "[text]") {
  model::Model value = languageModel();
  value.id = "kimi-k2";
  value.provider = "openai";
  schema::RequestOptions options;
  options.maxTokens = 1024;
  options.stop = std::vector<std::string>{"END"};
  options.native = schema::NativeOptions{{"parallelToolCalls", false}};
  schema::HttpOptions http;
  http.body = Json{{"extra_body", true}};
  options.http = http;
  value.language->options = options;
  value.language->compatibility = schema::LanguageModelCompatibility{
      .sanitizer = schema::LanguageModelSanitizerCompatibility::moonshot};

  auto request_input = input();
  request_input.model = value;
  request_input.prompt = Json("Say hello.");
  const auto request = text::request(request_input);

  REQUIRE(request.model.language->options->maxTokens == std::optional<double>(1024));
  REQUIRE(request.model.language->options->stop == std::optional<std::vector<std::string>>({"END"}));
  REQUIRE(request.model.language->options->native == std::optional<schema::NativeOptions>(
                                                      schema::NativeOptions{{"parallelToolCalls", false}}));
  REQUIRE(request.model.language->options->http->body == std::optional<Json>(Json{{"extra_body", true}}));
  REQUIRE(request.model.language->compatibility->sanitizer ==
          std::optional<schema::LanguageModelSanitizerCompatibility>(
              schema::LanguageModelSanitizerCompatibility::moonshot));
  REQUIRE(!request.maxTokens);
  REQUIRE(!request.native);
  REQUIRE(!request.http);
}

TEST_CASE("reads tool choice strings only as modes", "[text]") {
  const auto choose = [](const std::variant<std::string, schema::ToolChoice> &choice) {
    auto request_input = input();
    request_input.prompt = Json("Use tools if needed.");
    request_input.toolChoice = choice;
    return text::request(request_input).toolChoice;
  };

  REQUIRE(choose(std::string("auto")) == std::optional<schema::ToolChoice>(schema::ToolChoice{.type = "auto"}));
  REQUIRE(choose(std::string("none")) == std::optional<schema::ToolChoice>(schema::ToolChoice{.type = "none"}));
  REQUIRE(choose(std::string("required")) ==
          std::optional<schema::ToolChoice>(schema::ToolChoice{.type = "required"}));
  REQUIRE(choose(schema::ToolChoice{.type = "tool", .name = std::string("required")}) ==
          std::optional<schema::ToolChoice>(schema::ToolChoice{.type = "tool", .name = std::string("required")}));
  try {
    choose(std::string("lookup"));
    FAIL("expected an invalid request");
  } catch (const schema::AIError &error) {
    REQUIRE(error.message().find("force a tool with { type: \"tool\", name: \"lookup\" }") != std::string::npos);
  }
}

TEST_CASE("builds assistant tool calls and tool result messages", "[text]") {
  const schema::ToolCallPart call{.id = "call_1", .name = "lookup", .input = Json{{"query", "weather"}}};
  const schema::ToolResultPart object_result{
      .id = "call_1", .name = "lookup", .result = schema::defaultToolResultValue(Json{{"temperature", 72}})};
  const schema::ToolResultPart text_result{
      .id = "call_2", .name = "lookup", .result = schema::defaultToolResultValue(Json("22°C and clear"))};
  const schema::ToolResultPart json_string_result{
      .id = "call_3",
      .name = "lookup",
      .result = schema::makeToolResultValue(Json("22°C and clear"), std::string("json"))};

  const auto assistant = schema::makeAssistant(Json::array({lazycode::schema::encode(call)}));
  REQUIRE(std::get<schema::AssistantMessage>(assistant).content ==
          std::vector<schema::AssistantPart>{call});
  REQUIRE(schema::defaultToolResultValue(Json("22°C and clear")) == text_result.result);
  REQUIRE(schema::defaultToolResultValue(Json{{"temperature", 72}}) == object_result.result);
  REQUIRE(schema::makeToolResultValue(Json("22°C and clear"), std::string("json")) == json_string_result.result);
  REQUIRE(std::get<schema::ToolMessage>(schema::makeTool({object_result})).content ==
          std::vector<schema::ToolResultPart>{object_result});
  REQUIRE(std::get<schema::ToolMessage>(schema::makeTool({text_result})).content ==
          std::vector<schema::ToolResultPart>{text_result});
  REQUIRE(std::get<schema::ToolMessage>(schema::makeTool({json_string_result})).content ==
          std::vector<schema::ToolResultPart>{json_string_result});

  const auto grouped = schema::makeTool({text_result, object_result, json_string_result});
  REQUIRE(std::holds_alternative<schema::ToolMessage>(grouped));
  REQUIRE(std::get<schema::ToolMessage>(grouped).content ==
          std::vector<schema::ToolResultPart>{text_result, object_result, json_string_result});
}

TEST_CASE("builds chronological text-only system updates separately from the initial system prompt",
          "[text]") {
  const auto update = schema::makeSystem(Json::array({lazycode::schema::encode(
      schema::TextPart{.text = "Use parameterized SQL.",
                       .cache = schema::CacheHint{.type = "ephemeral"}})}));
  auto request_input = input();
  request_input.system = Json("Initial operator prompt.");
  request_input.messages = {schema::user("Review this."), update};
  const auto request = text::request(request_input);

  REQUIRE(std::holds_alternative<schema::SystemMessage>(update));
  REQUIRE(std::get<schema::SystemMessage>(update).content ==
          std::vector<std::variant<schema::TextPart, schema::EffortPart>>{schema::TextPart{
              .text = "Use parameterized SQL.", .cache = schema::CacheHint{.type = "ephemeral"}}});
  REQUIRE(request.system == std::vector<schema::SystemPart>{schema::SystemPart{.text = "Initial operator prompt."}});
  REQUIRE(request.messages.size() == 2);
  REQUIRE(schema::role(request.messages[0]) == "user");
  REQUIRE(schema::role(request.messages[1]) == "system");
}

TEST_CASE("generates and streams from input or a prebuilt request", "[text]") {
  provider::Input declared;
  declared.id = "openai";
  declared.baseURL = api::BaseURL(std::string("https://api.openai.com/v1"));
  declared.auth = route::auth::apiKey({"OPENAI_API_KEY"});
  declared.apis.byKind[api::Kind::language] = {openai_chat::api()};
  auto factory = provider::make(declared);
  REQUIRE(factory);
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  settings.baseURL = "https://openai.test/v1";
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto selected = built.value().language("gpt-4o-mini");
  REQUIRE(selected);
  const auto model = selected.value();

  const std::string sse =
      "data: {\"id\":\"chatcmpl_fixture\",\"choices\":[{\"delta\":{\"content\":\"Hello\"}}]}\n\n"
      "data: {\"id\":\"chatcmpl_fixture\",\"choices\":[{\"delta\":{},\"finish_reason\":\"stop\"}]}\n\n";
  executor::Execute execute =
      [sse](const executor::HttpRequest &request, const executor::HttpMiddleware &,
            const executor::ExecuteOptions &)
      -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({sse});
    co_return lazycode::Result<executor::HttpResponse, schema::AIError>::ok(std::move(response));
  };
  const auto service = client::textOperations(executor::Interface{execute});

  text::RequestInput request_input;
  request_input.model = model;
  request_input.prompt = Json("Say hello.");
  const auto request = text::request(request_input);

  const auto generated = runAwaitable(runtime::generate(service, request_input));
  REQUIRE(generated.hasValue());
  const auto generated_from_request = runAwaitable(runtime::generate(service, request));
  REQUIRE(generated_from_request.hasValue());
  REQUIRE(schema::text(schema::Message(generated.value().message)) == "Hello");
  REQUIRE(schema::text(schema::Message(generated_from_request.value().message)) ==
          schema::text(schema::Message(generated.value().message)));

  const auto streamed = runAwaitable(lazycode::util::runCollect(runtime::stream(service, request_input)));
  REQUIRE(streamed.hasValue());
  const auto streamed_from_request = runAwaitable(lazycode::util::runCollect(runtime::stream(service, request)));
  REQUIRE(streamed_from_request.hasValue());
  const bool has_delta = std::any_of(streamed.value().begin(), streamed.value().end(),
                                     [](const schema::StreamEvent &event) {
                                       return std::holds_alternative<schema::TextDelta>(event);
                                     });
  REQUIRE(has_delta);
  REQUIRE(streamed_from_request.value() == streamed.value());
}
