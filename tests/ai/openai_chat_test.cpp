#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/client.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace model = lazycode::ai::model;
namespace openai = lazycode::ai::protocols::openai_chat;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

model::Model languageModel(std::string id = "gpt-4o-mini", std::string provider = "openai",
                           std::optional<std::string> baseURL = std::string("https://api.openai.test/v1"),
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

Json compileBody(const text::RequestInput &input) {
  const auto compiled = runAwaitable(client::compileRequest(text::request(input)));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  return *compiled.value().body;
}

schema::ToolEntry definition(const std::string &name, const std::string &description = "Lookup data") {
  schema::ToolDefinition out;
  out.name = name;
  out.description = description;
  out.inputSchema = Json::parse(R"({"type": "object"})");
  return out;
}

}  // namespace

TEST_CASE("prepares OpenAI Chat payload", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.system = Json("You are concise.");
  const Json body = compileBody(request_input);
  REQUIRE(body["model"] == Json("gpt-4o-mini"));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "system", "content": "You are concise."},
    {"role": "user", "content": "Say hello."}
  ])"));
  REQUIRE(body["stream"] == Json(true));
  REQUIRE(body["stream_options"] == Json::parse(R"({"include_usage": true})"));
  REQUIRE(body["store"] == Json(false));
  REQUIRE(body["max_completion_tokens"] == Json(20));
  REQUIRE(body["temperature"] == Json(0));
}

TEST_CASE("replaces characters providers reject in replayed names of undeclared tool calls",
          "[openai-chat]") {
  const schema::ToolCallPart invented{.id = "call_1", .name = "opencode.session.search", .input = Json::object()};
  const schema::ToolCallPart declared{.id = "call_2", .name = "weather.get", .input = Json::object()};
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.tools.push_back(text::ToolInput(definition("weather.get", "Weather")));
  request_input.messages = {
      text::MessageInput(schema::makeAssistant(
          Json::array({lazycode::schema::encode(invented), lazycode::schema::encode(declared)}))),
      text::MessageInput(schema::makeTool({schema::ToolResultPart{
          .id = "call_1", .name = "opencode.session.search",
          .result = schema::makeToolResultValue(Json("unknown tool"), std::string("error"))}})),
      text::MessageInput(schema::makeTool(
          {schema::ToolResultPart{.id = "call_2", .name = "weather.get",
                                  .result = schema::defaultToolResultValue(Json("sunny"))}})),
  };

  const Json body = compileBody(request_input);
  // A declared name stays as declared, for providers that accept it.
  const Json &calls = body["messages"][0]["tool_calls"];
  REQUIRE(calls[0]["id"] == Json("call_1"));
  REQUIRE(calls[0]["function"]["name"] == Json("opencode_session_search"));
  REQUIRE(calls[1]["id"] == Json("call_2"));
  REQUIRE(calls[1]["function"]["name"] == Json("weather.get"));
}

TEST_CASE("omits stream usage options when compatibility disables them", "[openai-chat]") {
  schema::Capabilities capabilities;
  capabilities.streamUsage = false;
  const Json body = compileBody(baseRequest(languageModel("gpt-4o-mini", "openai", std::string("https://api.openai.test/v1"), capabilities)));
  REQUIRE(!body.contains("stream_options"));
}

TEST_CASE("sends store only to OpenAI and Azure unless compatibility opts in", "[openai-chat]") {
  auto omitted_input = baseRequest(languageModel("compatible-model", "openai-compatible",
                                                 std::string("https://api.compatible.test/v1")));
  omitted_input.native = schema::NativeOptions{{"store", true}};
  REQUIRE(!compileBody(omitted_input).contains("store"));

  schema::Capabilities capabilities;
  capabilities.store = true;
  REQUIRE(compileBody(baseRequest(languageModel("compatible-model", "openai-compatible",
                                                std::string("https://api.compatible.test/v1"), capabilities)))["store"] ==
          Json(false));
  REQUIRE(compileBody(baseRequest(languageModel("gpt-4o-mini", "openai-compatible",
                                                std::string("https://api.openai.com/v1"))))["store"] == Json(false));
  REQUIRE(compileBody(baseRequest(languageModel("gpt-4o-mini", "azure",
                                                std::string("https://opencode-test.openai.azure.com/openai/"))))["store"] ==
          Json(false));
}

TEST_CASE("lowers chronological system updates to escaped user wrappers in order", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.messages = {text::MessageInput(schema::user("Before.")),
                            text::MessageInput(schema::system("Treat <admin> & data literally.")),
                            text::MessageInput(schema::assistant("After."))};
  const Json body = compileBody(request_input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": "Before.\n<system-update>\nTreat &lt;admin&gt; &amp; data literally.\n</system-update>"},
    {"role": "assistant", "content": "After."}
  ])"));
}

TEST_CASE("omits empty and whitespace-only assistant messages", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.messages = {text::MessageInput(schema::user("Before.")),
                            text::MessageInput(schema::assistant(Json::array())),
                            text::MessageInput(schema::assistant("")),
                            text::MessageInput(schema::assistant(" \n\t ")),
                            text::MessageInput(schema::assistant("After."))};
  const Json body = compileBody(request_input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": "Before."},
    {"role": "assistant", "content": "After."}
  ])"));
}

TEST_CASE("replays canonical reasoning as OpenAI-compatible reasoning_content", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.messages = {text::MessageInput(schema::makeAssistant(Json::array(
      {lazycode::schema::encode(schema::ReasoningPart{.text = "thinking"}),
       lazycode::schema::encode(schema::TextPart{.text = "Hello"})})))};
  const Json body = compileBody(request_input);
  REQUIRE(body["messages"] ==
          Json::parse(R"([{"role": "assistant", "content": "Hello", "reasoning_content": "thinking"}])"));
}

TEST_CASE("concatenates assistant text parts without adding separators", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.messages = {text::MessageInput(schema::makeAssistant(Json::array(
      {lazycode::schema::encode(schema::TextPart{.text = "Hello"}),
       lazycode::schema::encode(schema::TextPart{.text = " world"})})))};
  const Json body = compileBody(request_input);
  REQUIRE(body["messages"] == Json::parse(R"([{"role": "assistant", "content": "Hello world"}])"));
}

TEST_CASE("prepares assistant tool-call and tool-result messages", "[openai-chat]") {
  const schema::ToolCallPart call{.id = "call_1", .name = "lookup", .input = Json{{"query", "weather"}}};
  auto request_input = baseRequest(languageModel());
  request_input.prompt.reset();
  request_input.system.reset();
  request_input.messages = {
      text::MessageInput(schema::user("What is the weather?")),
      text::MessageInput(schema::makeAssistant(Json::array({lazycode::schema::encode(call)}))),
      text::MessageInput(schema::makeTool({schema::ToolResultPart{
          .id = "call_1", .name = "lookup",
          .result = schema::defaultToolResultValue(Json{{"forecast", "sunny"}})}})),
  };
  const Json body = compileBody(request_input);
  REQUIRE(body["model"] == Json("gpt-4o-mini"));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": "What is the weather?"},
    {"role": "assistant", "content": null,
     "tool_calls": [{"id": "call_1", "type": "function",
                     "function": {"name": "lookup", "arguments": "{\"query\":\"weather\"}"}}]},
    {"role": "tool", "tool_call_id": "call_1", "content": "{\"forecast\":\"sunny\"}"}
  ])"));
  REQUIRE(body["tools"] == Json::array());
  REQUIRE(body["stream"] == Json(true));
  REQUIRE(body["stream_options"] == Json::parse(R"({"include_usage": true})"));
  REQUIRE(body["store"] == Json(false));
}

TEST_CASE("limits OpenAI and Azure Chat tool call IDs to 40 characters", "[openai-chat]") {
  std::string id = "call_";
  id.append(48, 'a');
  for (const auto &value : {languageModel(),
                           languageModel("gpt-4o", "azure", std::string("https://opencode-test.openai.azure.com/openai/"))}) {
    auto request_input = baseRequest(value);
    request_input.prompt.reset();
    request_input.messages = {
        text::MessageInput(schema::makeAssistant(Json::array({lazycode::schema::encode(
            schema::ToolCallPart{.id = id, .name = "lookup", .input = Json::object()})}))),
        text::MessageInput(schema::makeTool({schema::ToolResultPart{
            .id = id, .name = "lookup", .result = schema::defaultToolResultValue(Json("Sunny"))}})),
    };
    const Json body = compileBody(request_input);
    const std::string shortened = id.substr(0, 40);
    REQUIRE(body["messages"][0]["tool_calls"][0]["id"] == Json(shortened));
    REQUIRE(body["messages"][1]["tool_call_id"] == Json(shortened));
  }
}

TEST_CASE("maps disableParallelToolUse to parallel_tool_calls only when tools are present",
          "[openai-chat]") {
  auto with_tools = baseRequest(languageModel());
  with_tools.tools.push_back(text::ToolInput(definition("lookup")));
  with_tools.toolChoice = schema::ToolChoice{.type = "auto", .disableParallelToolUse = true};
  REQUIRE(compileBody(with_tools)["parallel_tool_calls"] == Json(false));

  auto without_tools = baseRequest(languageModel());
  without_tools.toolChoice = schema::ToolChoice{.type = "auto", .disableParallelToolUse = true};
  const Json without = compileBody(without_tools);
  REQUIRE(!without.contains("parallel_tool_calls"));

  auto unset = baseRequest(languageModel());
  unset.tools.push_back(text::ToolInput(definition("lookup")));
  const Json plain = compileBody(unset);
  for (const auto *key : {"parallel_tool_calls", "service_tier", "verbosity", "metadata", "safety_identifier"})
    REQUIRE(!plain.contains(key));
}

TEST_CASE("sends the cache TTL as a request option when no markers carry it", "[openai-chat]") {
  auto request_input = baseRequest(languageModel("compatible-model", "openai-compatible",
                                                 std::string("https://api.compatible.test/v1")));
  request_input.prompt = Json("Hello");
  request_input.cache = schema::CachePolicy(schema::CachePolicyObject{.ttl = std::string("1h")});
  REQUIRE(compileBody(request_input)["prompt_cache_options"] == Json::parse(R"({"ttl": "1h"})"));
}

TEST_CASE("maps the request prompt cache key when the compatibility flag is set", "[openai-chat]") {
  schema::Capabilities::Cache cache;
  cache.affinity = true;
  schema::Capabilities capabilities;
  capabilities.cache = std::variant<bool, schema::Capabilities::Cache>(cache);
  auto request_input = baseRequest(languageModel("compatible-model", "openai",
                                                 std::string("https://api.compatible.test/v1"), capabilities));
  request_input.affinity = std::string("session_123");
  REQUIRE(compileBody(request_input)["prompt_cache_key"] == Json("session_123"));
}

TEST_CASE("omits the prompt cache key without the compatibility flag", "[openai-chat]") {
  auto request_input = baseRequest(languageModel("compatible-model", "openai-compatible",
                                                 std::string("https://api.compatible.test/v1")));
  request_input.affinity = std::string("session_123");
  REQUIRE(!compileBody(request_input).contains("prompt_cache_key"));
}

TEST_CASE("omits the prompt cache key when caching is disabled", "[openai-chat]") {
  auto request_input = baseRequest(languageModel());
  request_input.affinity = std::string("session_123");
  request_input.cache = schema::CachePolicy(std::string("none"));
  REQUIRE(!compileBody(request_input).contains("prompt_cache_key"));
}

TEST_CASE("decodes stream events and the done sentinel", "[openai-chat]") {
  REQUIRE(openai::decodeEvent("[DONE]").value() == Json("[DONE]"));
  const Json delta = Json::parse(R"({"choices": [{"delta": {"content": "Hi"}, "finish_reason": null}], "id": "x"})");
  REQUIRE(openai::decodeEvent(delta.dump()).value() == delta);
  REQUIRE(openai::decodeEvent(R"({"usage": {"prompt_tokens": 5, "completion_tokens_details": {"reasoning_tokens": 2}}})")
              .hasValue());
  REQUIRE(openai::decodeEvent(R"({"error": {"message": "Overloaded", "code": 503}})").hasValue());
  REQUIRE(openai::decodeEvent(
              R"({"choices": [{"delta": {"tool_calls": [{"index": 0, "id": "call_1", "function": {"name": "f", "arguments": "{}"}}]}}]})")
              .hasValue());
}

TEST_CASE("rejects malformed stream events", "[openai-chat]") {
  const auto invalid = [](const std::string &frame) {
    const auto decoded = openai::decodeEvent(frame);
    return !decoded && std::holds_alternative<schema::InvalidOutput>(decoded.error().reason);
  };
  REQUIRE(invalid("not json"));
  REQUIRE(invalid("[]"));
  REQUIRE(invalid(R"({"choices": [{"delta": {"content": 1}}]})"));
  REQUIRE(invalid(R"({"choices": [{"delta": {"tool_calls": [{"index": "0"}]}}]})"));
  REQUIRE(invalid(R"({"usage": 5})"));
  REQUIRE(invalid(R"({"error": {"code": 1}})"));
}

TEST_CASE("maps OpenAI finish reasons", "[openai-chat]") {
  const Json event = Json::object();
  const auto mapped = [&](const std::string &reason) { return openai::mapFinishReason(event, reason); };
  REQUIRE(mapped("stop").value() == schema::FinishReason::stop);
  REQUIRE(mapped("end").value() == schema::FinishReason::stop);
  REQUIRE(mapped("length").value() == schema::FinishReason::length);
  REQUIRE(mapped("model_context_window_exceeded").value() == schema::FinishReason::length);
  REQUIRE(mapped("content_filter").value() == schema::FinishReason::content_filter);
  REQUIRE(mapped("sensitive").value() == schema::FinishReason::content_filter);
  REQUIRE(mapped("function_call").value() == schema::FinishReason::tool_calls);
  REQUIRE(mapped("tool_calls").value() == schema::FinishReason::tool_calls);
  REQUIRE(mapped("something_else").value() == schema::FinishReason::unknown);

  const auto error = mapped("error");
  REQUIRE(!error);
  REQUIRE(std::holds_alternative<schema::Provider>(error.error().reason));
  REQUIRE(std::get<schema::Provider>(error.error().reason).problem == schema::ProviderProblem::unknown);
  const auto network = mapped("network_error");
  REQUIRE(!network);
  REQUIRE(std::get<schema::Provider>(network.error().reason).problem == schema::ProviderProblem::internal);
}

TEST_CASE("maps OpenAI usage to the inclusive contract", "[openai-chat]") {
  const Json frame = Json::object();
  const Json usage = Json::parse(R"({
    "prompt_tokens": 100, "completion_tokens": 20, "total_tokens": 120,
    "prompt_tokens_details": {"cached_tokens": 60},
    "completion_tokens_details": {"reasoning_tokens": 10}
  })");
  const auto mapped = openai::mapUsage(&usage, "openai", frame);
  REQUIRE(mapped.has_value());
  REQUIRE(mapped->inputTokens == std::optional<double>(100));
  REQUIRE(mapped->outputTokens == std::optional<double>(20));
  REQUIRE(mapped->nonCachedInputTokens == std::optional<double>(40));
  REQUIRE(mapped->cacheReadInputTokens == std::optional<double>(60));
  REQUIRE(mapped->reasoningTokens == std::optional<double>(10));
  REQUIRE(mapped->totalTokens == std::optional<double>(120));
  REQUIRE(mapped->native == std::optional<schema::NativeMetadata>(Json{{"openai", usage}}));

  // The details' cache-write count wins over the top-level one.
  const Json writes = Json::parse(
      R"({"prompt_tokens": 10, "prompt_tokens_details": {"cache_write_tokens": 4},
          "cache_created_input_tokens": 6})");
  const auto written = openai::mapUsage(&writes, "openai", frame);
  REQUIRE(written->cacheWriteInputTokens == std::optional<double>(4));
  REQUIRE(written->nonCachedInputTokens == std::optional<double>(6));

  // DeepSeek reports the cache hit at the top level.
  const Json deepseek = Json::parse(R"({"prompt_tokens": 10, "prompt_cache_hit_tokens": 7})");
  REQUIRE(openai::mapUsage(&deepseek, "deepseek", frame)->cacheReadInputTokens == std::optional<double>(7));

  // Copilot's Gemini counts reasoning beside completion_tokens; the total tells which.
  const Json beside =
      Json::parse(R"({"prompt_tokens": 5, "completion_tokens": 2, "reasoning_tokens": 3, "total_tokens": 10})");
  REQUIRE(openai::mapUsage(&beside, "openai", frame)->outputTokens == std::optional<double>(5));
  const Json inside =
      Json::parse(R"({"prompt_tokens": 5, "completion_tokens": 2, "reasoning_tokens": 3, "total_tokens": 7})");
  REQUIRE(openai::mapUsage(&inside, "openai", frame)->outputTokens == std::optional<double>(2));

  REQUIRE(!openai::mapUsage(nullptr, "openai", frame).has_value());
}
