#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/tool.hpp"
#include "ai/tool_runtime.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

namespace {

namespace schema = lazycode::ai::schema;
namespace tool = lazycode::ai::tool;
namespace runtime = lazycode::ai::tool_runtime;

using Json = lazycode::schema::Json;
using Outcome = lazycode::Result<Json, schema::ToolFailure>;

Json objectSchema(Json properties = Json::object(), Json required = Json::array()) {
  return Json{{"type", "object"},
              {"properties", std::move(properties)},
              {"required", std::move(required)},
              {"additionalProperties", false}};
}

Json emptyObjectSchema() { return objectSchema(); }
Json stringSchema() { return Json{{"type", "string"}}; }

schema::ToolCallPart call(std::string id, std::string name, Json input,
                          std::optional<std::string> nameSpace = std::nullopt,
                          std::optional<Json> native = std::nullopt) {
  schema::ToolCallPart out;
  out.id = std::move(id);
  out.name = std::move(name);
  out.nameSpace = std::move(nameSpace);
  out.input = std::move(input);
  out.native = std::move(native);
  return out;
}

tool::Execute syncExecute(std::function<Json(const Json &, const tool::ExecuteContext &)> fn) {
  return [fn = std::move(fn)](const Json &input, const tool::ExecuteContext &context)
             -> asio::awaitable<Outcome> {
    try {
      co_return Outcome::ok(fn(input, context));
    } catch (const std::exception &error) {
      schema::ToolFailure failure;
      failure.message = error.what();
      co_return Outcome::err(std::move(failure));
    }
  };
}

tool::Config typedConfig(std::string name, std::string description, Json input,
                         std::optional<Json> output = std::nullopt) {
  tool::Config config;
  config.name = std::move(name);
  config.description = std::move(description);
  config.input = std::move(input);
  config.output = std::move(output);
  config.typed = true;
  return config;
}

tool::Config rawConfig(std::string name, std::string description, Json input,
                       std::optional<Json> output = std::nullopt) {
  tool::Config config;
  config.name = std::move(name);
  config.description = std::move(description);
  config.input = std::move(input);
  config.output = std::move(output);
  config.typed = false;
  return config;
}

const schema::ToolResult &onlyEvent(const runtime::DispatchResult &result) {
  REQUIRE(result.events.size() == 1);
  REQUIRE(std::holds_alternative<schema::ToolResult>(result.events[0]));
  return std::get<schema::ToolResult>(result.events[0]);
}

}  // namespace

TEST_CASE("dispatches namespaced calls by qualified identity", "[tool-runtime]") {
  std::optional<tool::ExecuteContext> context;
  auto lookupConfig = typedConfig("crm.lookup", "Look up a customer.", emptyObjectSchema(), stringSchema());
  lookupConfig.execute = syncExecute([&](const Json &, const tool::ExecuteContext &value) {
    context = value;
    return Json("customer");
  });
  auto unqualifiedConfig = typedConfig("lookup", "Unqualified lookup.", emptyObjectSchema());
  unqualifiedConfig.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("wrong"); });

  const std::vector<tool::Tool> tools{tool::build(lookupConfig), tool::build(unqualifiedConfig)};
  auto dispatched = runAwaitable(runtime::dispatch(tools, call("call_1", "lookup", Json::object(), "crm")));
  REQUIRE(dispatched.hasValue());
  REQUIRE(dispatched.value().result == schema::ToolResultValue(schema::ToolResultText{Json("customer")}));
  REQUIRE(context.has_value());
  REQUIRE(context->id == "call_1");
  REQUIRE(context->name == "lookup");
  REQUIRE(context->nameSpace == std::optional<std::string>("crm"));
  const auto &event = onlyEvent(dispatched.value());
  REQUIRE(event.id == "call_1");
  REQUIRE(event.name == "lookup");
  REQUIRE(event.nameSpace == std::optional<std::string>("crm"));
}

TEST_CASE("runs replaced async, sync, and throwing execute functions without crashing", "[tool-runtime]") {
  auto config = typedConfig("greet", "Greet.", emptyObjectSchema());
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("a"); });
  const tool::Tool base = tool::build(config);
  const auto callPart = call("call_1", "greet", Json::object());

  tool::Tool asyncTool = base;
  asyncTool.execute = [](const Json &, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    co_return Outcome::ok(Json("from-promise"));
  };
  auto asyncResult = runAwaitable(runtime::dispatch(std::vector<tool::Tool>{asyncTool}, callPart));
  REQUIRE(asyncResult.hasValue());
  REQUIRE(asyncResult.value().result == schema::ToolResultValue(schema::ToolResultText{Json("from-promise")}));

  tool::Tool syncTool = base;
  syncTool.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("from-sync"); });
  auto syncResult = runAwaitable(runtime::dispatch(std::vector<tool::Tool>{syncTool}, callPart));
  REQUIRE(syncResult.hasValue());
  REQUIRE(syncResult.value().result == schema::ToolResultValue(schema::ToolResultText{Json("from-sync")}));

  tool::Tool syncThrow = base;
  syncThrow.execute = [](const Json &, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    throw std::runtime_error("sync boom");
  };
  auto thrownResult = runAwaitable(runtime::dispatch(std::vector<tool::Tool>{syncThrow}, callPart));
  REQUIRE(thrownResult.hasValue());
  REQUIRE(thrownResult.value().result ==
          schema::ToolResultValue(schema::ToolResultError{Json("sync boom")}));

  tool::Tool asyncReject = base;
  asyncReject.execute = [](const Json &, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    throw std::runtime_error("async boom");
    co_return Outcome::ok(Json());
  };
  auto rejectedResult = runAwaitable(runtime::dispatch(std::vector<tool::Tool>{asyncReject}, callPart));
  REQUIRE(rejectedResult.hasValue());
  REQUIRE(rejectedResult.value().result ==
          schema::ToolResultValue(schema::ToolResultError{Json("async boom")}));
}

TEST_CASE("projects encoded typed tool success into canonical model content", "[tool-runtime]") {
  struct ProjectedCall {
    std::string id;
    Json input;
    Json output;
  };
  std::vector<ProjectedCall> calls;
  const Json inputSchema = objectSchema(Json{{"prefix", Json{{"type", "string"}}}}, Json::array({"prefix"}));
  const Json outputSchema =
      objectSchema(Json{{"count", Json{{"type", "number"}}}}, Json::array({"count"}));
  auto config = typedConfig("projected", "Project an encoded success.", inputSchema, std::optional<Json>(outputSchema));
  config.encodeOutput = [outputSchema](const Json &value) -> tool::DecodeResult {
    auto valid = tool::validateSchema(outputSchema, value);
    if (!valid) return valid;
    Json out = valid.value();
    out["count"] = std::to_string(out["count"].get<int>());
    return tool::DecodeResult::ok(std::move(out));
  };
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"count", 2}};
  });
  config.toModelOutput = [&](const tool::ModelOutputInput &value) {
    calls.push_back({value.id, value.input, value.output});
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{lazycode::schema::tool::TextContent{
            value.input["prefix"].get<std::string>() + ":" + value.output["count"].get<std::string>()}});
  };

  const std::vector<tool::Tool> projectedTools{tool::build(config)};
  const auto dispatched = runAwaitable(runtime::dispatch(
      projectedTools, call("call_projected", "projected", Json{{"prefix", "count"}})));
  REQUIRE(dispatched.hasValue());
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].id == "call_projected");
  REQUIRE(calls[0].input == Json{{"prefix", "count"}});
  REQUIRE(calls[0].output == Json{{"count", "2"}});
  REQUIRE(dispatched.value().result == schema::ToolResultValue(schema::ToolResultText{Json("count:2")}));
  REQUIRE(onlyEvent(dispatched.value()).result == schema::ToolResultValue(schema::ToolResultText{Json("count:2")}));
}

TEST_CASE("keeps empty toModelOutput arrays as empty content instead of falling back to raw output",
          "[tool-runtime]") {
  auto objectConfig = typedConfig("redacted_object", "Hide structured output.", emptyObjectSchema(),
                                  objectSchema(Json{{"secret", stringSchema()}}, Json::array({"secret"})));
  objectConfig.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"secret", "top-secret"}};
  });
  objectConfig.toModelOutput = [](const tool::ModelOutputInput &) {
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{});
  };

  auto textConfig = typedConfig("redacted_text", "Hide string output.", emptyObjectSchema(), stringSchema());
  textConfig.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("top-secret"); });
  textConfig.toModelOutput = [](const tool::ModelOutputInput &) {
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{});
  };

  const auto objectResult = runAwaitable(
      runtime::dispatch(std::vector<tool::Tool>{tool::build(objectConfig)}, call("c1", "redacted_object", Json::object())));
  REQUIRE(objectResult.hasValue());
  REQUIRE(objectResult.value().result ==
          schema::ToolResultValue(schema::ToolResultContent{std::vector<lazycode::schema::tool::Content>{}}));

  const auto textResult =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(textConfig)}, call("c2", "redacted_text", Json::object())));
  REQUIRE(textResult.hasValue());
  REQUIRE(textResult.value().result ==
          schema::ToolResultValue(schema::ToolResultContent{std::vector<lazycode::schema::tool::Content>{}}));
}

TEST_CASE("preserves provider metadata on dispatched tool results", "[tool-runtime]") {
  auto config = typedConfig("text", "Return text.", emptyObjectSchema(), stringSchema());
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("hello"); });
  const tool::Tool text = tool::build(config);
  const Json native = {{"google", {{"thoughtSignature", "provider_sig"}}}};
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{text}, call("call_1", "text", Json::object(), std::nullopt, std::optional<Json>(native))));
  REQUIRE(dispatched.hasValue());
  const auto &event = onlyEvent(dispatched.value());
  REQUIRE(event.result == schema::ToolResultValue(schema::ToolResultText{Json("hello")}));
  REQUIRE(event.native == std::optional<Json>(native));

  const auto failed =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{}, call("call_2", "missing", Json::object(), std::nullopt, std::optional<Json>(native))));
  REQUIRE(failed.hasValue());
  const auto &failedEvent = onlyEvent(failed.value());
  REQUIRE(failedEvent.result ==
          schema::ToolResultValue(schema::ToolResultError{
              Json("No tool named \"missing\" is currently available. Please use a tool from the available tool list.")}));
  REQUIRE(failedEvent.native == std::optional<Json>(native));
}

TEST_CASE("uses the narrow default projection for encoded typed success", "[tool-runtime]") {
  auto textConfig = typedConfig("text", "Return text.", emptyObjectSchema(), stringSchema());
  textConfig.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json("hello"); });
  auto jsonConfig = typedConfig("json", "Return JSON.", emptyObjectSchema(),
                                objectSchema(Json{{"ok", Json{{"type", "boolean"}}}}, Json::array({"ok"})));
  jsonConfig.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"ok", true}};
  });

  const auto textResult =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(textConfig)}, call("call_text", "text", Json::object())));
  REQUIRE(textResult.hasValue());
  REQUIRE(textResult.value().result == schema::ToolResultValue(schema::ToolResultText{Json("hello")}));

  const auto jsonResult =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(jsonConfig)}, call("call_json", "json", Json::object())));
  REQUIRE(jsonResult.hasValue());
  REQUIRE(jsonResult.value().result ==
          schema::ToolResultValue(schema::ToolResultJson{Json{{"ok", true}}}));
}

TEST_CASE("sends model media as content", "[tool-runtime]") {
  auto config = typedConfig(
      "image", "Return an image.", emptyObjectSchema(),
      objectSchema(Json{{"mime", stringSchema()}, {"data", stringSchema()}}, Json::array({"mime", "data"})));
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"mime", "image/png"}, {"data", "AAECAw=="}};
  });
  config.toModelOutput = [](const tool::ModelOutputInput &value) {
    const std::string mime = value.output["mime"].get<std::string>();
    const std::string data = value.output["data"].get<std::string>();
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{lazycode::schema::tool::FileContent{
            "data:" + mime + ";base64," + data, mime, std::nullopt}});
  };
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_image", "image", Json::object())));
  REQUIRE(dispatched.hasValue());
  REQUIRE(dispatched.value().result ==
          schema::ToolResultValue(schema::ToolResultContent{
              {lazycode::schema::tool::FileContent{"data:image/png;base64,AAECAw==", "image/png", std::nullopt}}}));
}

TEST_CASE("does not leak raw tool output when toModelOutput returns an empty array", "[tool-runtime]") {
  auto config = rawConfig("secret_op", "Run an operation with redacted output.", emptyObjectSchema());
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"secret", "leak"}};
  });
  config.toModelOutput = [](const tool::ModelOutputInput &) {
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{});
  };
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_secret", "secret_op", Json::object())));
  REQUIRE(dispatched.hasValue());
  REQUIRE(dispatched.value().result ==
          schema::ToolResultValue(schema::ToolResultContent{std::vector<lazycode::schema::tool::Content>{}}));
  REQUIRE(lazycode::schema::encode(dispatched.value().result).dump().find("leak") == std::string::npos);
}

TEST_CASE("models canonical tool files with URIs", "[tool-runtime]") {
  for (const std::string uri :
       {"data:image/png;base64,AAAA", "https://example.test/image.png", "file:///tmp/image.png"}) {
    const auto decoded = lazycode::schema::decode<lazycode::schema::tool::Content>(
        Json{{"type", "file"}, {"uri", uri}, {"mime", "image/png"}});
    REQUIRE(decoded.hasValue());
    REQUIRE(std::holds_alternative<lazycode::schema::tool::FileContent>(decoded.value()));
    const auto &file = std::get<lazycode::schema::tool::FileContent>(decoded.value());
    REQUIRE(file.uri == uri);
    REQUIRE(file.mime == "image/png");
    REQUIRE(!file.name.has_value());
  }
}

TEST_CASE("settles projected URL files as canonical tool results", "[tool-runtime]") {
  auto config = typedConfig("remote", "Return a remote file.", emptyObjectSchema(),
                            objectSchema(Json{{"ok", Json{{"type", "boolean"}}}}, Json::array({"ok"})));
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) { return Json{{"ok", true}}; });
  config.toModelOutput = [](const tool::ModelOutputInput &) {
    return std::optional<std::vector<lazycode::schema::tool::Content>>(
        std::vector<lazycode::schema::tool::Content>{lazycode::schema::tool::FileContent{
            "https://example.test/image.png", "image/png", std::nullopt}});
  };
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_remote", "remote", Json::object())));
  REQUIRE(dispatched.hasValue());
  REQUIRE(dispatched.value().result ==
          schema::ToolResultValue(schema::ToolResultContent{
              {lazycode::schema::tool::FileContent{"https://example.test/image.png", "image/png", std::nullopt}}}));
  REQUIRE(dispatched.value().events.size() == 1);
  REQUIRE(lazycode::ai::schema::tag(dispatched.value().events[0]) == "tool-result");
}

TEST_CASE("derives typed output schemas and preserves dynamic output schemas", "[tool-runtime]") {
  const Json typedOutput =
      objectSchema(Json{{"temperature", Json{{"type", "number"}}}, {"condition", stringSchema()}},
                   Json::array({"temperature", "condition"}));
  auto typed = typedConfig("get_weather", "Get weather.", emptyObjectSchema(), std::optional<Json>(typedOutput));
  const auto typedDefinitions = tool::toDefinitions(std::vector<tool::Tool>{tool::build(typed)});
  REQUIRE(typedDefinitions.size() == 1);
  const auto &typedDefinition = typedDefinitions[0];
  REQUIRE(typedDefinition.type == "tool");
  REQUIRE(typedDefinition.inputSchema == emptyObjectSchema());
  REQUIRE(typedDefinition.outputSchema == std::optional<Json>(typedOutput));

  const Json dynamicOutput = {{"type", "object"}, {"properties", {{"result", {{"type", "string"}}}}}};
  auto dynamic = rawConfig("dynamic", "Dynamic tool.", Json{{"type", "object"}}, std::optional<Json>(dynamicOutput));
  const auto dynamicDefinitions = tool::toDefinitions(std::vector<tool::Tool>{tool::build(dynamic)});
  REQUIRE(dynamicDefinitions.size() == 1);
  REQUIRE(dynamicDefinitions[0].outputSchema == std::optional<Json>(dynamicOutput));
}

TEST_CASE("does not mistake dynamic tool output fields for dispatcher state", "[tool-runtime]") {
  const Json callerOwned = {{"type", "json"}, {"value", {{"ok", true}}}, {"events", Json::array({"caller-owned"})}};
  auto config = rawConfig("eventful", "Return an events field.", emptyObjectSchema());
  config.execute = syncExecute([callerOwned](const Json &, const tool::ExecuteContext &) { return callerOwned; });
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_1", "eventful", Json::object())));
  REQUIRE(dispatched.hasValue());
  const schema::ToolResultValue expected =
      schema::ToolResultJson{Json{{"ok", true}}, Json{{"events", Json::array({"caller-owned"})}}};
  REQUIRE(dispatched.value().result == expected);
  REQUIRE(onlyEvent(dispatched.value()).result == expected);
  REQUIRE(lazycode::schema::encode(dispatched.value().result) == callerOwned);
}

TEST_CASE("projects malformed tagged dynamic output as opaque JSON", "[tool-runtime]") {
  const Json malformed = {{"type", "content"}, {"value", Json::array({{{"type", "text"}}})}};
  auto config = rawConfig("dynamic", "Return caller-defined JSON.", emptyObjectSchema());
  config.execute = syncExecute([malformed](const Json &, const tool::ExecuteContext &) { return malformed; });
  const auto dispatched =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_1", "dynamic", Json::object())));
  REQUIRE(dispatched.hasValue());
  REQUIRE(dispatched.value().result == schema::ToolResultValue(schema::ToolResultJson{malformed}));
  REQUIRE(onlyEvent(dispatched.value()).result == schema::ToolResultValue(schema::ToolResultJson{malformed}));
}

TEST_CASE("turns unknown tools, missing handlers, invalid input and ToolFailure into error results",
          "[tool-runtime]") {
  auto config = typedConfig("get_weather", "Get weather.",
                            objectSchema(Json{{"city", stringSchema()}}, Json::array({"city"})), stringSchema());
  config.execute = [](const Json &input, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    if (input["city"] == "FAIL") {
      schema::ToolFailure failure;
      failure.message = "Weather lookup failed for FAIL";
      co_return Outcome::err(std::move(failure));
    }
    co_return Outcome::ok(Json("sunny"));
  };
  const tool::Tool weather = tool::build(config);

  const auto unknown =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{weather}, call("call_1", "missing_tool", Json::object())));
  REQUIRE(unknown.hasValue());
  REQUIRE(unknown.value().result ==
          schema::ToolResultValue(schema::ToolResultError{
              Json("No tool named \"missing_tool\" is currently available. Please use a tool from the available tool list.")}));

  auto schemaOnly = weather;
  schemaOnly.execute = {};
  const auto missingHandler = runAwaitable(runtime::dispatch(std::vector<tool::Tool>{schemaOnly}, call("call_2", "get_weather", Json::object())));
  REQUIRE(missingHandler.hasValue());
  REQUIRE(missingHandler.value().result ==
          schema::ToolResultValue(schema::ToolResultError{Json("Tool has no execute handler: get_weather")}));

  const auto invalid =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{weather}, call("call_3", "get_weather", Json{{"city", 42}})));
  REQUIRE(invalid.hasValue());
  REQUIRE(std::holds_alternative<schema::ToolResultError>(invalid.value().result));
  const auto &invalidMessage =
      std::get<schema::ToolResultError>(invalid.value().result).value.get<std::string>();
  REQUIRE(invalidMessage.rfind("Invalid tool input:", 0) == 0);
  REQUIRE(invalidMessage.find("Expected string") != std::string::npos);
  REQUIRE(invalidMessage.find("[\"city\"]") != std::string::npos);

  const auto failed =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{weather}, call("call_4", "get_weather", Json{{"city", "FAIL"}})));
  REQUIRE(failed.hasValue());
  REQUIRE(failed.value().result ==
          schema::ToolResultValue(schema::ToolResultError{Json("Weather lookup failed for FAIL")}));
}

TEST_CASE("fails with InvalidOutput when a tool result breaks its output schema", "[tool-runtime]") {
  auto config = typedConfig("broken", "Return the wrong shape.", emptyObjectSchema(),
                            objectSchema(Json{{"temperature", Json{{"type", "number"}}}},
                                         Json::array({"temperature"})));
  config.execute = syncExecute([](const Json &, const tool::ExecuteContext &) {
    return Json{{"temperature", "hot"}};
  });
  const auto result =
      runAwaitable(runtime::dispatch(std::vector<tool::Tool>{tool::build(config)}, call("call_1", "broken", Json::object())));
  REQUIRE(!result.hasValue());
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error().reason));
  REQUIRE(result.error().message().find(
              "Tool broken returned a value that doesn't match its output schema: Expected number") !=
          std::string::npos);
}

TEST_CASE("runs pending calls concurrently with results in call order", "[tool-runtime]") {
  auto shared = std::make_shared<std::atomic<int>>(0);
  auto peak = std::make_shared<std::atomic<int>>(0);
  const auto makeSlow = [&](const std::string &name) {
    auto config = typedConfig(name, "Wait.", emptyObjectSchema(), stringSchema());
    config.execute = [shared, peak, name](const Json &, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
      const int active = ++(*shared);
      int seen = peak->load();
      while (active > seen && !peak->compare_exchange_weak(seen, active)) {
      }
      const auto executor = co_await asio::this_coro::executor;
      asio::steady_timer timer(executor);
      timer.expires_after(std::chrono::milliseconds(20));
      co_await timer.async_wait(asio::use_awaitable);
      --(*shared);
      co_return Outcome::ok(Json(name));
    };
    return tool::build(config);
  };
  const std::vector<tool::Tool> tools{makeSlow("first"), makeSlow("second")};
  std::vector<runtime::PendingCall> calls;
  calls.push_back(runtime::PendingCall{call("call_1", "first", Json::object()), std::nullopt});
  calls.push_back(runtime::PendingCall{call("call_2", "second", Json::object()), std::nullopt});
  const auto results = runAwaitable(runtime::runTools(tools, calls));
  REQUIRE(results.hasValue());
  REQUIRE(results.value().size() == 2);
  REQUIRE(results.value()[0].result == schema::ToolResultValue(schema::ToolResultText{Json("first")}));
  REQUIRE(results.value()[1].result == schema::ToolResultValue(schema::ToolResultText{Json("second")}));
  REQUIRE(peak->load() >= 2);

  const auto pendingError = runAwaitable(runtime::runTools(
      tools, {runtime::PendingCall{call("call_3", "first", Json::object()), std::string("Invalid tool arguments")}}));
  REQUIRE(pendingError.hasValue());
  REQUIRE(pendingError.value()[0].result ==
          schema::ToolResultValue(schema::ToolResultError{Json("Invalid tool arguments")}));
}

TEST_CASE("requests carry executable Tool values as compiled wire definitions", "[tool-runtime]") {
  auto config = typedConfig("lookup", "Look up a customer.", emptyObjectSchema(), stringSchema());
  config.freeform = schema::Freeform(lazycode::schema::tool::FreeformText{.field = "query"});
  REQUIRE_THROWS_AS(tool::build(config), std::invalid_argument);

  auto valid = typedConfig("lookup", "Look up a customer.",
                           objectSchema(Json{{"query", stringSchema()}}, Json::array({"query"})), stringSchema());
  valid.async = true;
  const auto built = tool::build(valid);
  const auto &definition = tool::definition(built);
  REQUIRE(definition.name == "lookup");
  REQUIRE(definition.description == "Look up a customer.");
  REQUIRE(definition.async == std::optional<bool>(true));
  REQUIRE(definition.inputSchema == valid.input);
  REQUIRE(definition.outputSchema == valid.output);
}
