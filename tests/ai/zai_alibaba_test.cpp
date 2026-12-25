#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/protocols/alibaba_chat.hpp"
#include "ai/protocols/alibaba_messages.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/zai_chat.hpp"
#include "ai/protocols/zai_messages.hpp"
#include "ai/route/client.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace alibaba_chat = lazycode::ai::protocols::alibaba_chat;
namespace alibaba_messages = lazycode::ai::protocols::alibaba_messages;
namespace anthropic = lazycode::ai::protocols::anthropic_messages;
namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace compat = lazycode::schema::model_compatibility;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
namespace openai_chat = lazycode::ai::protocols::openai_chat;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace zai_chat = lazycode::ai::protocols::zai_chat;
namespace zai_messages = lazycode::ai::protocols::zai_messages;

using Json = lazycode::schema::Json;

model::Model modelFor(api::LanguageApi value, std::string id, std::string provider,
                      std::optional<schema::LanguageModelCompatibility> compatibility = std::nullopt,
                      std::optional<schema::Capabilities> capabilities = std::nullopt) {
  value.host.baseURL = api::BaseURL(std::string("https://example.test/v1"));
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(id);
  out.provider = std::move(provider);
  out.language = model::LanguageFields{
      .api = std::move(value), .capabilities = std::move(capabilities), .compatibility = std::move(compatibility)};
  return out;
}

route::Request requestFor(const model::Model &value, std::optional<Json> native = std::nullopt) {
  route::Request out;
  out.model = value;
  out.messages.push_back(schema::user(Json("Hello")));
  out.native = std::move(native);
  return out;
}

Json bodyOf(const route::LanguageProtocol &protocol, const route::Request &request) {
  auto result = runAwaitable(protocol.body.from(request));
  REQUIRE(result);
  return result.value();
}

bool bodyFails(const route::LanguageProtocol &protocol, const route::Request &request) {
  auto result = runAwaitable(protocol.body.from(request));
  return !result;
}

schema::ToolEntry definition(const std::string &name = "lookup") {
  schema::ToolDefinition out;
  out.name = name;
  out.description = "Look up data";
  out.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  return out;
}

}  // namespace

TEST_CASE("Z.AI Messages lowers thinking without an Anthropic budget", "[zai-messages]") {
  const auto protocol = zai_messages::protocol();
  REQUIRE(protocol.id == "zai-messages");
  REQUIRE(protocol.nativeKeys ==
          std::vector<std::string>{"contextManagement", "thinking", "effort",        "service_tier", "serviceTier",
                                   "speed",             "metadata", "container",     "inference_geo", "inferenceGeo",
                                   "cache_control",     "cacheControl", "output_config", "outputConfig",
                                   "effort",            "thinking"});
  const auto value = modelFor(zai_messages::api(), "claude-fable-5-1", "zai");
  auto body = bodyOf(protocol, requestFor(value, Json{{"thinking", {{"type", "enabled"}}}, {"effort", "low"}}));
  REQUIRE(body["thinking"] == Json{{"type", "enabled"}});
  REQUIRE(body["output_config"]["effort"] == Json("low"));
  REQUIRE_FALSE(body["thinking"].contains("budget_tokens"));

  // Removing the typed thinking option also removes Anthropic's synthetic default.
  const auto plain = bodyOf(protocol, requestFor(value));
  REQUIRE_FALSE(plain.contains("thinking"));

  route::Request withExtra =
      requestFor(value, Json{{"thinking", {{"type", "disabled"}}}, {"effort", "high"}, {"extra", 7}});
  const Json raw = bodyOf(protocol, withExtra);
  REQUIRE_FALSE(raw.contains("extra"));
  const Json merged = route::protocol::withNative(protocol, withExtra, raw);
  REQUIRE(merged["extra"] == Json(7));
  REQUIRE(merged["thinking"] == Json{{"type", "disabled"}});
}

TEST_CASE("Z.AI Messages rejects malformed thinking options", "[zai-messages]") {
  const auto protocol = zai_messages::protocol();
  const auto value = modelFor(zai_messages::api(), "glm-4.6", "zai");
  REQUIRE(bodyFails(protocol, requestFor(value, Json::array())));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"effort", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"effort", nullptr}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", nullptr}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", "enabled"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", Json::object()}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", 1}}}})));
  const Json body = bodyOf(protocol, requestFor(value, Json{{"thinking", {{"type", "adaptive"}, {"extra", 1}}}}));
  REQUIRE(body["thinking"] == Json{{"type", "adaptive"}});
}

TEST_CASE("Alibaba Messages fits the thinking budget under max_tokens", "[alibaba-messages]") {
  const auto protocol = alibaba_messages::protocol();
  REQUIRE(protocol.id == "alibaba-messages");
  REQUIRE(protocol.nativeKeys ==
          std::vector<std::string>{"contextManagement", "thinking", "effort",        "service_tier", "serviceTier",
                                   "speed",             "metadata", "container",     "inference_geo", "inferenceGeo",
                                   "cache_control",     "cacheControl", "output_config", "outputConfig",
                                   "effort",            "thinking"});
  const auto value = modelFor(alibaba_messages::api(), "claude-fable-5-1", "alibaba");

  auto request = requestFor(value, Json{{"thinking", {{"type", "enabled"},
                                                       {"budgetTokens", 900},
                                                       {"budget_tokens", 50}}}});
  request.maxTokens = 1000;
  auto body = bodyOf(protocol, request);
  REQUIRE(body["thinking"] == Json{{"type", "enabled"}, {"budget_tokens", 500}});

  auto under = requestFor(value, Json{{"thinking", {{"type", "enabled"}, {"budget_tokens", 200}}}});
  under.maxTokens = 1000;
  REQUIRE(bodyOf(protocol, under)["thinking"] == Json{{"type", "enabled"}, {"budget_tokens", 200}});

  auto noBudget = requestFor(value, Json{{"thinking", {{"type", "enabled"}}}});
  REQUIRE(bodyOf(protocol, noBudget)["thinking"] == Json{{"type", "enabled"}});

  auto defaultLimit = requestFor(value, Json{{"thinking", {{"type", "enabled"}, {"budgetTokens", 20000}}}});
  REQUIRE(bodyOf(protocol, defaultLimit)["thinking"] ==
          Json{{"type", "enabled"}, {"budget_tokens", 16000}});

  const auto plain = bodyOf(protocol, requestFor(value));
  REQUIRE_FALSE(plain.contains("thinking"));
}

TEST_CASE("Alibaba Messages rejects malformed thinking options", "[alibaba-messages]") {
  const auto protocol = alibaba_messages::protocol();
  const auto value = modelFor(alibaba_messages::api(), "qwen-plus", "alibaba");
  REQUIRE(bodyFails(protocol, requestFor(value, Json("bad"))));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", Json::array()}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", Json::object()}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", nullptr}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", "enabled"}, {"budgetTokens", 1.5}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", "enabled"}, {"budget_tokens", nullptr}}}})));
  const Json body = bodyOf(
      protocol, requestFor(value, Json{{"thinking", {{"type", "disabled"}, {"unknown", true}}}}));
  REQUIRE(body["thinking"] == Json{{"type", "disabled"}});
}

TEST_CASE("Z.AI Chat maps dialect fields and auto-enables tool streaming", "[zai-chat]") {
  const auto compatibility = zai_chat::compatibility();
  REQUIRE(compatibility.maxTokensField == compat::MaxTokensField::max_tokens);
  REQUIRE(compatibility.reasoningField == std::optional<std::string>("reasoning_content"));
  REQUIRE(compatibility.zaiToolStream == std::optional<bool>(false));
  const auto caps = zai_chat::capabilities();
  REQUIRE(caps.tools);
  REQUIRE(caps.tools->strict == std::optional<bool>(false));

  const auto apiValue = zai_chat::api();
  REQUIRE(apiValue.name == "chat-completions");
  REQUIRE(apiValue.wire->protocol.id == "zai-chat");
  REQUIRE(apiValue.host.nativeKeys == zai_chat::protocol().nativeKeys);
  REQUIRE(apiValue.host.nativeKeys ==
          std::vector<std::string>{"store",            "metadata",       "safetyIdentifier", "streamOptions",
                                   "topLogprobs",      "reasoningEffort", "reasoningSummary", "include",
                                   "textVerbosity",    "serviceTier",    "truncation",        "allowedTools",
                                   "maxToolCalls",     "parallelToolCalls", "contextManagement", "reasoningMode",
                                   "reasoningContext", "reasoningEffort", "thinking",         "toolStream",
                                   "doSample",         "responseFormat", "requestID",         "userID"});
  const auto apiCaps = api::byModel(*apiValue.capabilities, "glm-4.6");
  REQUIRE(apiCaps);
  REQUIRE(apiCaps->tools);
  REQUIRE(apiCaps->tools->strict == std::optional<bool>(false));
  REQUIRE(openai_chat::api().wire->protocol.id == "openai-chat");

  const auto protocol = zai_chat::protocol();
  const auto value = modelFor(apiValue, "glm-4.6", "zai", compatibility);
  auto request = requestFor(value, Json{{"reasoningEffort", "low"},
                                        {"thinking", {{"type", "enabled"}, {"clear_thinking", false}}},
                                        {"toolStream", true},
                                        {"doSample", false},
                                        {"responseFormat", {{"type", "json_object"}}},
                                        {"requestID", "req-1"},
                                        {"userID", "user-1"},
                                        {"unknownExtra", 9}});
  request.tools.push_back(definition());
  request.maxTokens = 20;
  const Json body = bodyOf(protocol, request);
  REQUIRE(body["reasoning_effort"] == Json("low"));
  REQUIRE(body["thinking"] == Json{{"type", "enabled"}, {"clear_thinking", false}});
  REQUIRE(body["tool_stream"] == Json(true));
  REQUIRE(body["do_sample"] == Json(false));
  REQUIRE(body["response_format"] == Json{{"type", "json_object"}});
  REQUIRE(body["request_id"] == Json("req-1"));
  REQUIRE(body["user_id"] == Json("user-1"));
  REQUIRE(body["max_tokens"] == Json(20));
  REQUIRE_FALSE(body.contains("unknownExtra"));
  REQUIRE(route::protocol::withNative(protocol, request, body)["unknownExtra"] == Json(9));

  const auto noTools = bodyOf(protocol, requestFor(value));
  REQUIRE_FALSE(noTools.contains("tool_stream"));

  // An explicit false wins over automatic detection and an empty thinking object is preserved.
  auto explicitOff = requestFor(value, Json{{"toolStream", false}, {"thinking", Json::object()}});
  explicitOff.tools.push_back(definition());
  const Json offBody = bodyOf(protocol, explicitOff);
  REQUIRE(offBody["tool_stream"] == Json(false));
  REQUIRE(offBody["thinking"] == Json::object());

  // Upstream's spread erases base tool_stream when this dialect computes none.
  const auto baseValue = modelFor(apiValue, "glm-custom", "zai");
  auto erased = requestFor(baseValue);
  erased.tools.push_back(definition());
  const Json erasedBody = bodyOf(protocol, erased);
  REQUIRE(erasedBody.contains("tools"));
  REQUIRE_FALSE(erasedBody.contains("tool_stream"));

  struct Case {
    std::string id;
    bool expected;
  };
  const std::vector<Case> cases = {
      {"glm-4.6", true},        {"GLM-4.6", true},         {"glm-4.6-air", true},
      {"glm-4.10", true},       {"glm-5", true},           {"glm-04.06", true},
      {"org/glm-4.6", true},    {"glm-40", true},          {"glm-4.5", false},
      {"glm-4", false},         {"glm-4.6x", false},       {"glm-4.6:latest", false},
      {"xglm-4.6", false},      {"glm-3.9", false},
  };
  for (const auto &item : cases) {
    const auto modelValue = modelFor(apiValue, item.id, "zai", compatibility);
    auto candidate = requestFor(modelValue);
    candidate.tools.push_back(definition());
    const Json candidateBody = bodyOf(protocol, candidate);
    if (item.expected) {
      REQUIRE(candidateBody.contains("tool_stream"));
      REQUIRE(candidateBody["tool_stream"] == Json(true));
    } else {
      REQUIRE_FALSE(candidateBody.contains("tool_stream"));
    }
  }
}

TEST_CASE("Z.AI Chat rejects malformed options", "[zai-chat]") {
  const auto protocol = zai_chat::protocol();
  const auto value = modelFor(zai_chat::api(), "glm-4.6", "zai", zai_chat::compatibility());
  REQUIRE(bodyFails(protocol, requestFor(value, Json("bad"))));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"reasoningEffort", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", "enabled"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", 1}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"clear_thinking", nullptr}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"clear_thinking", "no"}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"toolStream", "yes"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"doSample", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"responseFormat", "json"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"responseFormat", Json::object()}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"responseFormat", {{"type", false}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"requestID", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"userID", nullptr}})));
}

TEST_CASE("Alibaba Chat maps dialect options, cache controls, and capabilities", "[alibaba-chat]") {
  const auto compatibility = alibaba_chat::compatibility();
  REQUIRE(compatibility.maxTokensField == compat::MaxTokensField::max_completion_tokens);
  REQUIRE(compatibility.reasoningField == std::optional<std::string>("reasoning_content"));
  REQUIRE(compatibility.zaiToolStream == std::optional<bool>(false));
  const auto baseCaps = alibaba_chat::capabilities();
  REQUIRE(baseCaps.tools);
  REQUIRE(baseCaps.tools->strict == std::optional<bool>(false));
  REQUIRE_FALSE(baseCaps.cache.has_value());

  const auto apiValue = alibaba_chat::api();
  REQUIRE(apiValue.name == "chat-completions");
  REQUIRE(apiValue.wire->protocol.id == "alibaba-chat");
  REQUIRE(apiValue.host.nativeKeys == alibaba_chat::protocol().nativeKeys);
  REQUIRE(apiValue.host.nativeKeys ==
          std::vector<std::string>{"store",          "metadata",          "safetyIdentifier", "streamOptions",
                                   "topLogprobs",    "reasoningEffort",   "reasoningSummary", "include",
                                   "textVerbosity",  "serviceTier",       "truncation",       "allowedTools",
                                   "maxToolCalls",   "parallelToolCalls", "contextManagement", "reasoningMode",
                                   "reasoningContext", "reasoningEffort", "enableThinking",   "thinkingBudget",
                                   "preserveThinking", "clearThinking",   "thinking",         "toolStream",
                                   "parallelToolCalls", "repetitionPenalty", "responseFormat", "enableSearch",
                                   "searchOptions"});
  const auto qwen = api::byModel(*apiValue.capabilities, "Qwen3-Max");
  REQUIRE(qwen);
  REQUIRE(qwen->tools);
  REQUIRE(qwen->tools->strict == std::optional<bool>(false));
  REQUIRE(qwen->cache);
  REQUIRE(std::holds_alternative<schema::Capabilities::Cache>(*qwen->cache));
  const auto &cache = std::get<schema::Capabilities::Cache>(*qwen->cache);
  REQUIRE(cache.explicit_);
  REQUIRE(std::holds_alternative<schema::Capabilities::CacheExplicit>(*cache.explicit_));
  const auto &explicit_ = std::get<schema::Capabilities::CacheExplicit>(*cache.explicit_);
  REQUIRE(explicit_.targets == std::vector<std::string>{"system", "messages"});
  REQUIRE(api::byModel(*apiValue.capabilities, "QWEN3")->cache.has_value());
  const auto other = api::byModel(*apiValue.capabilities, "glm-4.6");
  REQUIRE(other);
  REQUIRE_FALSE(other->cache.has_value());

  const auto protocol = alibaba_chat::protocol();
  const auto value = modelFor(apiValue, "qwen-plus", "alibaba", compatibility);
  auto request = requestFor(value, Json{{"reasoningEffort", "medium"},
                                        {"enableThinking", false},
                                        {"thinkingBudget", 120},
                                        {"preserveThinking", true},
                                        {"clearThinking", false},
                                        {"thinking", {{"type", "adaptive"}}},
                                        {"toolStream", true},
                                        {"parallelToolCalls", false},
                                        {"repetitionPenalty", 1.1},
                                        {"responseFormat", {{"type", "json_schema"},
                                                            {"json_schema", {{"type", "object"}}}}},
                                        {"enableSearch", true},
                                        {"searchOptions", {{"forced_search", false},
                                                           {"search_strategy", "turbo"},
                                                           {"enable_search_extension", true}}}});
  request.maxTokens = 100;
  request.topK = 40;
  const Json body = bodyOf(protocol, request);
  REQUIRE(body["reasoning_effort"] == Json("medium"));
  REQUIRE(body["max_completion_tokens"] == Json(100));
  REQUIRE(body["enable_thinking"] == Json(false));
  REQUIRE(body["thinking_budget"] == Json(50));
  REQUIRE(body["preserve_thinking"] == Json(true));
  REQUIRE(body["clear_thinking"] == Json(false));
  REQUIRE(body["thinking"] == Json{{"type", "adaptive"}});
  REQUIRE(body["tool_stream"] == Json(true));
  REQUIRE(body["parallel_tool_calls"] == Json(false));
  REQUIRE(body["repetition_penalty"] == Json(1.1));
  REQUIRE(body["top_k"] == Json(40));
  REQUIRE(body["response_format"] ==
          Json{{"type", "json_schema"}, {"json_schema", {{"type", "object"}}}});
  REQUIRE(body["enable_search"] == Json(true));
  REQUIRE(body["search_options"] == Json{{"forced_search", false},
                                         {"search_strategy", "turbo"},
                                         {"enable_search_extension", true}});

  auto smallBudget = requestFor(value, Json{{"thinkingBudget", 30}});
  smallBudget.maxTokens = 100;
  REQUIRE(bodyOf(protocol, smallBudget)["thinking_budget"] == Json(30));

  auto plain = requestFor(value);
  REQUIRE_FALSE(bodyOf(protocol, plain).contains("thinking_budget"));

  // The tool-choice fallback only applies when the typed option is absent.
  auto disabled = requestFor(value);
  disabled.toolChoice = schema::ToolChoice{.type = "auto", .disableParallelToolUse = true};
  REQUIRE(bodyOf(protocol, disabled)["parallel_tool_calls"] == Json(false));
  auto parallel = requestFor(value);
  parallel.toolChoice = schema::ToolChoice{.type = "auto", .disableParallelToolUse = false};
  REQUIRE(bodyOf(protocol, parallel)["parallel_tool_calls"] == Json(true));
  auto unset = requestFor(value);
  unset.toolChoice = schema::ToolChoice{.type = "auto"};
  REQUIRE_FALSE(bodyOf(protocol, unset).contains("parallel_tool_calls"));
  auto overrideChoice = requestFor(value, Json{{"parallelToolCalls", true}});
  overrideChoice.toolChoice = schema::ToolChoice{.type = "auto", .disableParallelToolUse = true};
  REQUIRE(bodyOf(protocol, overrideChoice)["parallel_tool_calls"] == Json(true));
}

TEST_CASE("Alibaba Chat applies cache markers and data-url audio lowering", "[alibaba-chat]") {
  const auto protocol = alibaba_chat::protocol();
  const auto value = modelFor(alibaba_chat::api(), "glm-4.6", "alibaba", alibaba_chat::compatibility());

  schema::TextPart text;
  text.text = "Cached hello";
  text.cache = schema::CacheHint{"ephemeral", std::string("5m")};
  schema::MediaPart audio{media::base64("AQID", "audio/wav")};
  schema::UserMessage message;
  message.content.push_back(text);
  message.content.push_back(audio);
  auto request = requestFor(value);
  request.messages = {message};
  const Json body = bodyOf(protocol, request);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "text", "text": "Cached hello", "cache_control": {"type": "ephemeral", "ttl": "5m"}},
      {"type": "input_audio", "input_audio": {"data": "data:audio/wav;base64,AQID", "format": "wav"}}
    ]}
  ])"));
}

TEST_CASE("Alibaba Chat rejects malformed options", "[alibaba-chat]") {
  const auto protocol = alibaba_chat::protocol();
  const auto value = modelFor(alibaba_chat::api(), "qwen-plus", "alibaba", alibaba_chat::compatibility());
  REQUIRE(bodyFails(protocol, requestFor(value, Json::array())));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"enableThinking", "no"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinkingBudget", 1.5}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinkingBudget", nullptr}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"preserveThinking", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"clearThinking", 0}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", "adaptive"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", Json::object()}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"thinking", {{"type", 2}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"toolStream", "yes"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"parallelToolCalls", 1}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"repetitionPenalty", "1"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"responseFormat", "text"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"responseFormat", Json::object()}})));
  REQUIRE(bodyOf(protocol, requestFor(value, Json{{"responseFormat", {{"type", "json_schema"}}}}))["response_format"] ==
          Json{{"type", "json_schema"}});
  REQUIRE(bodyFails(
      protocol, requestFor(value, Json{{"responseFormat", {{"type", "json_schema"}, {"json_schema", nullptr}}}})));
  REQUIRE(bodyFails(
      protocol, requestFor(value, Json{{"responseFormat", {{"type", "json_schema"}, {"json_schema", Json::array()}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"enableSearch", "true"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"searchOptions", "turbo"}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"searchOptions", {{"forced_search", "yes"}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"searchOptions", {{"search_strategy", 1}}}})));
  REQUIRE(bodyFails(protocol, requestFor(value, Json{{"searchOptions", {{"enable_search_extension", 1}}}})));
  const Json body = bodyOf(protocol, requestFor(value, Json{{"unknown", true}, {"thinking", {{"type", "disabled"},
                                                                                          {"extra", 1}}}}));
  REQUIRE_FALSE(body.contains("unknown"));
  REQUIRE(body["thinking"] == Json{{"type", "disabled"}});
}

TEST_CASE("Z.AI Chat merges unknown native keys through its API protocol", "[zai-chat]") {
  const auto value = modelFor(zai_chat::api(), "glm-4.6", "zai", zai_chat::compatibility());
  text::RequestInput input;
  input.model = value;
  input.prompt = Json("Hello");
  input.native = Json{{"doSample", false}, {"unknownExtra", 7}};
  const auto compiled = runAwaitable(client::compileRequest(text::request(input)));
  REQUIRE(compiled);
  REQUIRE(compiled.value().protocol == "zai-chat");
  REQUIRE(compiled.value().body.has_value());
  REQUIRE((*compiled.value().body)["do_sample"] == Json(false));
  REQUIRE((*compiled.value().body)["unknownExtra"] == Json(7));
}
