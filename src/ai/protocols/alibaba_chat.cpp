#include "ai/protocols/alibaba_chat.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>

#include "ai/cache_policy.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::protocols::alibaba_chat {
namespace {

Json wireNumber(double value) {
  if (std::isfinite(value) && std::floor(value) == value &&
      value >= static_cast<double>(std::numeric_limits<int64_t>::min()) &&
      value <= static_cast<double>(std::numeric_limits<int64_t>::max()))
    return Json(static_cast<int64_t>(value));
  return Json(value);
}

template <class T>
void setOrErase(Json &body, const char *key, const std::optional<T> &value) {
  if (value)
    body[key] = *value;
  else
    body.erase(key);
}

std::string asciiLower(std::string value) {
  for (char &item : value)
    if (item >= 'A' && item <= 'Z') item = static_cast<char>(item + ('a' - 'A'));
  return value;
}

schema::Capabilities capabilitiesFor(const std::string &modelID) {
  schema::Capabilities out = schema::Capabilities();
  schema::Capabilities::Tools tools;
  tools.strict = false;
  out.tools = std::move(tools);
  if (asciiLower(modelID).rfind("qwen", 0) == 0) {
    schema::Capabilities::Cache cache;
    cache.explicit_ =
        std::variant<bool, schema::Capabilities::CacheExplicit>(cache_policy::QWEN);
    out.cache = std::variant<bool, schema::Capabilities::Cache>(std::move(cache));
  }
  return out;
}

}  // namespace

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input) {
  using Outcome = lazycode::Result<Options, schema::AIError>;
  try {
    if (!input.is_object())
      throw lazycode::schema::DecodeFailure{
          lazycode::schema::DecodeError{{lazycode::schema::Issue{"", "expected object, got " + std::string(input.type_name())}}}};
    lazycode::schema::ObjectDecoder fields(input);
    Options out;
    out.reasoningEffort = fields.optional<std::string>("reasoningEffort");
    out.enableThinking = fields.optional<bool>("enableThinking");
    if (fields.has("thinkingBudget")) out.thinkingBudget = fields.required<int64_t>("thinkingBudget");
    out.preserveThinking = fields.optional<bool>("preserveThinking");
    out.clearThinking = fields.optional<bool>("clearThinking");
    if (fields.has("thinking")) {
      const Json value = fields.required<Json>("thinking");
      lazycode::schema::ObjectDecoder thinking(value, "thinking");
      if (!value.is_object())
        thinking.failHere("expected object, got " + std::string(value.type_name()));
      Thinking decoded;
      decoded.type = thinking.required<std::string>("type");
      out.thinking = std::move(decoded);
    }
    out.toolStream = fields.optional<bool>("toolStream");
    out.parallelToolCalls = fields.optional<bool>("parallelToolCalls");
    out.repetitionPenalty = fields.optional<double>("repetitionPenalty");
    if (fields.has("responseFormat")) {
      const Json value = fields.required<Json>("responseFormat");
      lazycode::schema::ObjectDecoder format(value, "responseFormat");
      if (!value.is_object())
        format.failHere("expected object, got " + std::string(value.type_name()));
      ResponseFormat decoded;
      decoded.type = format.required<std::string>("type");
      if (format.has("json_schema")) {
        const Json schema = format.required<Json>("json_schema");
        if (!schema.is_object()) format.fail("json_schema", "expected object, got " + std::string(schema.type_name()));
        decoded.jsonSchema = schema;
      }
      out.responseFormat = std::move(decoded);
    }
    out.enableSearch = fields.optional<bool>("enableSearch");
    if (fields.has("searchOptions")) {
      const Json value = fields.required<Json>("searchOptions");
      lazycode::schema::ObjectDecoder search(value, "searchOptions");
      if (!value.is_object())
        search.failHere("expected object, got " + std::string(value.type_name()));
      SearchOptions decoded;
      decoded.forcedSearch = search.optional<bool>("forced_search");
      decoded.searchStrategy = search.optional<std::string>("search_strategy");
      decoded.enableSearchExtension = search.optional<bool>("enable_search_extension");
      out.searchOptions = std::move(decoded);
    }
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

schema::LanguageModelCompatibility compatibility() {
  schema::LanguageModelCompatibility out;
  out.maxTokensField = lazycode::schema::model_compatibility::MaxTokensField::max_completion_tokens;
  out.reasoningField = "reasoning_content";
  out.zaiToolStream = false;
  return out;
}

schema::Capabilities capabilities() { return capabilitiesFor(""); }

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "alibaba-chat";
  patch.nativeKeys = nativeKeys;
  patch.from = [](const route::Request &request,
                  const std::function<route::protocol::Effect<Json>(const route::Request &)> &)
      -> route::protocol::Effect<Json> {
    using Outcome = lazycode::Result<Json, schema::AIError>;
    const Json nativeInput =
        (!request.native || request.native->is_null()) ? Json::object() : *request.native;
    auto decoded = decodeOptions(nativeInput);
    if (!decoded) co_return Outcome::err(decoded.error());
    const Options &options = decoded.value();

    openai_chat::LoweringOptions lowering;
    lowering.audioData = std::string("data-url");
    lowering.cacheControl = utils::cache::cacheControl();
    auto result = co_await openai_chat::fromRequest(request, std::move(lowering));
    if (!result) co_return Outcome::err(result.error());
    Json body = std::move(result).value();

    setOrErase(body, "enable_thinking", options.enableThinking);
    // Alibaba also rejects an explicit budget that is not below `max_completion_tokens`.
    body.erase("thinking_budget");
    if (options.thinkingBudget) {
      const double budget = shared::fitThinkingBudget(static_cast<double>(*options.thinkingBudget), request.maxTokens);
      body["thinking_budget"] = wireNumber(budget);
    }
    setOrErase(body, "preserve_thinking", options.preserveThinking);
    setOrErase(body, "clear_thinking", options.clearThinking);
    body.erase("thinking");
    if (options.thinking) body["thinking"] = Json{{"type", options.thinking->type}};
    setOrErase(body, "tool_stream", options.toolStream);

    body.erase("parallel_tool_calls");
    std::optional<bool> parallel = options.parallelToolCalls;
    if (!parallel.has_value() && request.toolChoice && request.toolChoice->disableParallelToolUse)
      parallel = !*request.toolChoice->disableParallelToolUse;
    if (parallel) body["parallel_tool_calls"] = *parallel;

    body.erase("repetition_penalty");
    if (options.repetitionPenalty) body["repetition_penalty"] = wireNumber(*options.repetitionPenalty);
    body.erase("top_k");
    if (request.topK) body["top_k"] = wireNumber(*request.topK);
    body.erase("response_format");
    if (options.responseFormat) {
      Json format{{"type", options.responseFormat->type}};
      if (options.responseFormat->jsonSchema) format["json_schema"] = *options.responseFormat->jsonSchema;
      body["response_format"] = std::move(format);
    }
    setOrErase(body, "enable_search", options.enableSearch);
    body.erase("search_options");
    if (options.searchOptions) {
      Json search = Json::object();
      if (options.searchOptions->forcedSearch) search["forced_search"] = *options.searchOptions->forcedSearch;
      if (options.searchOptions->searchStrategy) search["search_strategy"] = *options.searchOptions->searchStrategy;
      if (options.searchOptions->enableSearchExtension)
        search["enable_search_extension"] = *options.searchOptions->enableSearchExtension;
      body["search_options"] = std::move(search);
    }
    co_return Outcome::ok(std::move(body));
  };
  return route::protocol::extend(openai_chat::protocol(), patch);
}

api::LanguageApi api() {
  route::HttpInput input;
  input.name = "chat-completions";
  input.protocol = protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(std::string(openai_chat::PATH));
  input.framing = route::framing::sseWithDone();
  std::function<std::optional<schema::Capabilities>(const std::string &)> caps =
      [](const std::string &modelID) -> std::optional<schema::Capabilities> {
    return capabilitiesFor(modelID);
  };
  input.capabilities = api::ByModel<schema::Capabilities>(caps);
  return route::http(std::move(input));
}

}  // namespace lazycode::ai::protocols::alibaba_chat
