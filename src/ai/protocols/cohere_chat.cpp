#include "ai/protocols/cohere_chat.hpp"

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/lifecycle.hpp"
#include "ai/protocols/utils/tool_stream.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::protocols::cohere_chat {

namespace {

using Outcome = lazycode::Result<Json, schema::AIError>;
using shared::invalidRequest;

Json textContent(const std::string &text) { return Json{{"type", "text"}, {"text", text}}; }

Json thinkingContent(const std::string &text) { return Json{{"type", "thinking"}, {"thinking", text}}; }

Json imageContent(const std::string &url) {
  return Json{{"type", "image_url"}, {"image_url", {{"url", url}}}};
}

lazycode::Result<Json, schema::AIError> lowerImage(const media::Asset &asset) {
  using ImageOutcome = lazycode::Result<Json, schema::AIError>;
  if (asset.kind() != media::Kind::image)
    return ImageOutcome::err(invalidRequest("Cohere Chat does not support media type " + asset.mediaType));
  if (const auto url = shared::mediaUrl(asset)) return ImageOutcome::ok(imageContent(*url));
  auto inline_ = shared::requireInlineMedia("Cohere Chat", asset);
  if (!inline_) return ImageOutcome::err(inline_.error());
  return ImageOutcome::ok(imageContent(inline_.value().dataUrl));
}

bool hasFileContent(const schema::ToolResultValue &result) {
  const auto *content = std::get_if<schema::ToolResultContent>(&result);
  if (content == nullptr) return false;
  for (const auto &item : content->value)
    if (std::holds_alternative<lazycode::schema::tool::FileContent>(item)) return true;
  return false;
}

bool isToolPlan(const schema::ReasoningPart &part) {
  if (!part.native || !part.native->is_object()) return false;
  const auto found = part.native->find("cohere");
  if (found == part.native->end() || !found->is_object()) return false;
  const auto plan = found->find("toolPlan");
  return plan != found->end() && plan->is_boolean() && plan->get<bool>();
}

}  // namespace

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input) {
  using OptionsOutcome = lazycode::Result<Options, schema::AIError>;
  if (!input.is_object()) return OptionsOutcome::err(invalidRequest("Invalid request: expected an object"));
  Options out;
  if (!input.contains("thinking")) return OptionsOutcome::ok(out);
  const Json &thinking = input["thinking"];
  if (!thinking.is_object())
    return OptionsOutcome::err(invalidRequest("Invalid request: thinking must be an object"));
  Thinking parsed;
  if (thinking.contains("type")) {
    if (!thinking["type"].is_string())
      return OptionsOutcome::err(invalidRequest("Invalid request: thinking type must be a string"));
    auto type = thinking["type"].get<std::string>();
    if (type != "enabled" && type != "disabled")
      return OptionsOutcome::err(invalidRequest("Invalid request: thinking type must be enabled or disabled"));
    parsed.type = std::move(type);
  }
  if (thinking.contains("tokenBudget")) {
    const Json &budget = thinking["tokenBudget"];
    const double value = budget.is_number() ? budget.get<double>() : 0;
    if (!budget.is_number() || std::floor(value) != value || value <= 0)
      return OptionsOutcome::err(invalidRequest("Invalid request: thinking tokenBudget must be a positive integer"));
    parsed.tokenBudget = value;
  }
  out.thinking = std::move(parsed);
  return OptionsOutcome::ok(std::move(out));
}

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request) {
  auto options = decodeOptions(request.native.value_or(Json::object()));
  if (!options) co_return Outcome::err(options.error());

  const auto definitions = lazycode::ai::flattenTools(request.tools);
  Json messages = Json::array();
  if (!request.system.empty()) {
    if (request.system.size() == 1) {
      messages.push_back(Json{{"role", "system"}, {"content", request.system[0].text}});
    } else {
      Json content = Json::array();
      for (const auto &part : request.system) content.push_back(textContent(part.text));
      messages.push_back(Json{{"role", "system"}, {"content", std::move(content)}});
    }
  }

  for (const auto &message : request.messages) {
    const auto messageRole = schema::role(message);
    if (messageRole == "system") {
      auto wrapped = shared::wrappedSystemUpdate("Cohere Chat", message);
      if (!wrapped) co_return Outcome::err(wrapped.error());
      messages.push_back(Json{{"role", "user"}, {"content", wrapped.value().text}});
      continue;
    }
    if (messageRole == "tool") {
      for (const auto &part : std::get<schema::ToolMessage>(message).content) {
        if (!hasFileContent(part.result)) {
          messages.push_back(Json{{"role", "tool"},
                                  {"tool_call_id", part.id},
                                  {"content", shared::toolResultText(part)}});
          continue;
        }
        Json content = Json::array();
        for (const auto &item : std::get<schema::ToolResultContent>(part.result).value) {
          if (const auto *text = std::get_if<lazycode::schema::tool::TextContent>(&item)) {
            content.push_back(textContent(text->text));
            continue;
          }
          const auto &file = std::get<lazycode::schema::tool::FileContent>(item);
          auto lowered = lowerImage(media::fromToolFile(file.uri, file.mime));
          if (!lowered) co_return Outcome::err(lowered.error());
          content.push_back(std::move(lowered).value());
        }
        messages.push_back(Json{{"role", "tool"}, {"tool_call_id", part.id}, {"content", std::move(content)}});
      }
      continue;
    }

    Json content = Json::array();
    Json calls = Json::array();
    std::vector<std::string> plans;
    if (messageRole == "user") {
      for (const auto &part : std::get<schema::UserMessage>(message).content) {
        if (const auto *text = std::get_if<schema::TextPart>(&part)) {
          content.push_back(textContent(text->text));
          continue;
        }
        auto lowered = lowerImage(std::get<schema::MediaPart>(part).media);
        if (!lowered) co_return Outcome::err(lowered.error());
        content.push_back(std::move(lowered).value());
      }
    } else {
      for (const auto &part : std::get<schema::AssistantMessage>(message).content) {
        if (const auto *text = std::get_if<schema::TextPart>(&part)) {
          content.push_back(textContent(text->text));
          continue;
        }
        if (const auto *reasoning = std::get_if<schema::ReasoningPart>(&part)) {
          if (isToolPlan(*reasoning))
            plans.push_back(reasoning->text);
          else
            content.push_back(thinkingContent(reasoning->text));
          continue;
        }
        if (const auto *call = std::get_if<schema::ToolCallPart>(&part)) {
          const Json input = call->input.is_null() ? Json::object() : call->input;
          calls.push_back(Json{{"id", call->id},
                               {"type", "function"},
                               {"function", {{"name", call->name},
                                             {"arguments", lazycode::ai::utils::json::encodeJson(input)}}}});
          continue;
        }
        co_return Outcome::err(shared::unsupportedContent("Cohere Chat", std::string(messageRole),
                                                          {"text", "reasoning", "tool-call"}));
      }
    }
    Json entry = Json{{"role", std::string(messageRole)}};
    if (!content.empty()) entry["content"] = std::move(content);
    if (!calls.empty()) entry["tool_calls"] = std::move(calls);
    if (!plans.empty()) {
      std::string plan;
      for (const auto &text : plans) plan += text;
      entry["tool_plan"] = std::move(plan);
    }
    messages.push_back(std::move(entry));
  }

  std::optional<std::string> selected;
  if (request.toolChoice && request.toolChoice->type == "tool") selected = request.toolChoice->name;
  std::vector<schema::ToolDefinition> tools = definitions;
  if (selected) {
    tools.clear();
    for (const auto &tool : definitions)
      if (tool.name == *selected) tools.push_back(tool);
    if (tools.empty()) co_return Outcome::err(invalidRequest("Cohere Chat tool choice must name an available tool"));
  }
  for (const auto &tool : tools)
    if (tool.native) co_return Outcome::err(invalidRequest("Cohere Chat does not support provider-defined tools"));

  Json body = Json::object();
  body["model"] = request.model.id;
  body["messages"] = std::move(messages);
  body["stream"] = true;
  if (!tools.empty()) {
    Json lowered = Json::array();
    for (const auto &tool : tools)
      lowered.push_back(Json{{"type", "function"},
                             {"function", {{"name", tool.name},
                                           {"description", tool.description},
                                           {"parameters", tool.inputSchema}}}});
    body["tools"] = std::move(lowered);
  }
  const std::string choice = request.toolChoice ? request.toolChoice->type : "auto";
  if (choice == "none") body["tool_choice"] = "NONE";
  if (choice == "required" || choice == "tool") body["tool_choice"] = "REQUIRED";
  if (options.value().thinking) {
    const auto &thinking = *options.value().thinking;
    Json lowered = Json{{"type", thinking.type.value_or("enabled")}};
    if (thinking.tokenBudget)
      lowered["token_budget"] = shared::fitThinkingBudget(*thinking.tokenBudget, request.maxTokens);
    body["thinking"] = std::move(lowered);
  }
  const auto put = [&](const char *key, const auto &value) {
    if (value) body[key] = *value;
  };
  put("max_tokens", request.maxTokens);
  put("temperature", request.temperature);
  put("p", request.topP);
  put("k", request.topK);
  put("seed", request.seed);
  put("stop_sequences", request.stop);
  put("frequency_penalty", request.frequencyPenalty);
  put("presence_penalty", request.presencePenalty);
  co_return Outcome::ok(std::move(body));
}

api::LanguageApi api() {
  route::HttpInput input;
  input.name = "cohere-chat";
  input.protocol = protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(std::string("/chat"));
  input.framing = route::framing::sse;
  return route::http(std::move(input));
}

}  // namespace lazycode::ai::protocols::cohere_chat

namespace lazycode::ai::protocols::cohere_chat {

// --- the stream -------------------------------------------------------------

namespace lifecycle = utils::lifecycle;
namespace tool_stream = utils::tool_stream;

namespace {

struct StreamState {
  lifecycle::State lifecycle;
  tool_stream::State<double> tools;
  bool finished = false;
};

Json strings(const std::set<std::string> &values) {
  Json out = Json::array();
  for (const auto &value : values) out.push_back(value);
  return out;
}

Json encodeState(const StreamState &state) {
  Json tools = Json::object();
  for (const auto &[index, tool] : state.tools) {
    Json entry = Json{{"id", tool.id}, {"name", tool.name}, {"input", tool.input}};
    if (tool.nameSpace) entry["nameSpace"] = *tool.nameSpace;
    if (tool.providerExecuted) entry["providerExecuted"] = *tool.providerExecuted;
    if (tool.native) entry["native"] = *tool.native;
    tools[std::to_string(index)] = std::move(entry);
  }
  return Json{{"lifecycle",
               {{"started", state.lifecycle.started},
                {"text", strings(state.lifecycle.text)},
                {"reasoning", strings(state.lifecycle.reasoning)},
                {"refused", state.lifecycle.refused}}},
              {"tools", std::move(tools)},
              {"finished", state.finished}};
}

StreamState decodeState(const Json &input) {
  StreamState out;
  if (!input.is_object()) return out;
  if (input.contains("lifecycle") && input["lifecycle"].is_object()) {
    const Json &lifecycle_state = input["lifecycle"];
    out.lifecycle.started = lifecycle_state.value("started", false);
    out.lifecycle.refused = lifecycle_state.value("refused", false);
    for (const auto &id : lifecycle_state.value("text", Json::array())) out.lifecycle.text.insert(id.get<std::string>());
    for (const auto &id : lifecycle_state.value("reasoning", Json::array()))
      out.lifecycle.reasoning.insert(id.get<std::string>());
  }
  if (input.contains("tools") && input["tools"].is_object()) {
    for (const auto &[key, entry] : input["tools"].items()) {
      tool_stream::PendingTool tool;
      tool.id = entry.value("id", "");
      tool.name = entry.value("name", "");
      if (entry.contains("nameSpace")) tool.nameSpace = entry["nameSpace"].get<std::string>();
      tool.input = entry.value("input", "");
      if (entry.contains("providerExecuted")) tool.providerExecuted = entry["providerExecuted"].get<bool>();
      if (entry.contains("native")) tool.native = entry["native"];
      out.tools[std::stod(key)] = std::move(tool);
    }
  }
  out.finished = input.value("finished", false);
  return out;
}

schema::FinishDetails finishDetails(const std::string &raw) {
  schema::FinishDetails out;
  out.raw = raw;
  if (raw == "COMPLETE" || raw == "STOP_SEQUENCE") {
    out.reason = schema::FinishReason::stop;
  } else if (raw == "MAX_TOKENS") {
    out.reason = schema::FinishReason::length;
  } else if (raw == "TOOL_CALL") {
    out.reason = schema::FinishReason::tool_calls;
  } else if (raw == "ERROR" || raw == "TIMEOUT") {
    out.reason = schema::FinishReason::error;
  } else {
    out.reason = schema::FinishReason::unknown;
  }
  return out;
}

std::optional<schema::Usage> mapUsage(const Json &usage) {
  schema::Usage out;
  if (usage.contains("tokens") && usage["tokens"].is_object()) {
    const Json &tokens = usage["tokens"];
    if (tokens.contains("input_tokens") && tokens["input_tokens"].is_number())
      out.inputTokens = tokens["input_tokens"].get<double>();
    if (tokens.contains("output_tokens") && tokens["output_tokens"].is_number())
      out.outputTokens = tokens["output_tokens"].get<double>();
    if (tokens.contains("reasoning_tokens") && tokens["reasoning_tokens"].is_number())
      out.reasoningTokens = tokens["reasoning_tokens"].get<double>();
  }
  if (usage.contains("cached_tokens") && usage["cached_tokens"].is_number())
    out.cacheReadInputTokens = usage["cached_tokens"].get<double>();
  out.nonCachedInputTokens = shared::subtractTokens(out.inputTokens, out.cacheReadInputTokens);
  out.totalTokens = shared::totalTokens(out.inputTokens, out.outputTokens, std::nullopt);
  out.native = Json{{"cohere", usage}};
  return out;
}

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

bool numberAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  return value != nullptr && value->is_number();
}

bool optionalStringAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  return value == nullptr || value->is_string();
}

bool optionalNumberAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  return value == nullptr || value->is_number();
}

bool validTokenCounts(const Json &value) {
  return value.is_object() && optionalNumberAt(value, "input_tokens") &&
         optionalNumberAt(value, "output_tokens") && optionalNumberAt(value, "reasoning_tokens");
}

bool validUsage(const Json &value) {
  if (!value.is_object()) return false;
  if (const Json *tokens = member(value, "tokens"); tokens != nullptr && !validTokenCounts(*tokens)) return false;
  if (const Json *billed = member(value, "billed_units"); billed != nullptr && !validTokenCounts(*billed)) return false;
  return optionalNumberAt(value, "cached_tokens");
}

bool validKnownEvent(const std::string &type, const Json &event) {
  if (type == "content-start" || type == "content-delta") {
    const Json *delta = member(event, "delta");
    const Json *message = delta ? member(*delta, "message") : nullptr;
    const Json *content = message ? member(*message, "content") : nullptr;
    return numberAt(event, "index") && content != nullptr && content->is_object() &&
           optionalStringAt(*content, "text") && optionalStringAt(*content, "thinking");
  }
  if (type == "content-end") return numberAt(event, "index");
  if (type == "tool-plan-delta") {
    const Json *delta = member(event, "delta");
    const Json *message = delta ? member(*delta, "message") : nullptr;
    const Json *plan = message ? member(*message, "tool_plan") : nullptr;
    return plan != nullptr && plan->is_string();
  }
  if (type == "tool-call-start" || type == "tool-call-delta") {
    const Json *delta = member(event, "delta");
    const Json *message = delta ? member(*delta, "message") : nullptr;
    const Json *calls = message ? member(*message, "tool_calls") : nullptr;
    if (!numberAt(event, "index") || calls == nullptr || !calls->is_object() || !optionalStringAt(*calls, "id"))
      return false;
    const Json *function = member(*calls, "function");
    return function != nullptr && function->is_object() && optionalStringAt(*function, "name") &&
           optionalStringAt(*function, "arguments");
  }
  if (type == "tool-call-end") return numberAt(event, "index");
  if (type == "message-end") {
    const Json *delta = member(event, "delta");
    const Json *reason = delta ? member(*delta, "finish_reason") : nullptr;
    const Json *usage = delta ? member(*delta, "usage") : nullptr;
    return reason != nullptr && reason->is_string() && (usage == nullptr || validUsage(*usage));
  }
  return true;
}

const std::set<std::string> KNOWN_TYPES = {
    "message-start", "content-start", "content-delta", "content-end", "tool-plan-delta",
    "tool-call-start", "tool-call-delta", "tool-call-end", "message-end", "citation-start",
    "citation-end"};

}  // namespace

lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  auto parsed = shared::parseJson("cohere-chat", frame, "Invalid JSON");
  if (!parsed) return Outcome::err(parsed.error());
  Json event = std::move(parsed).value();
  const Json *type = member(event, "type");
  if (type == nullptr || !type->is_string())
    return Outcome::err(shared::eventError("cohere-chat", "Invalid event", frame));
  const std::string name = type->get<std::string>();
  if (KNOWN_TYPES.count(name) == 0) return Outcome::ok(Json{{"type", "unknown"}});
  if (!validKnownEvent(name, event))
    return Outcome::err(shared::eventError("cohere-chat", "Invalid event", frame));
  return Outcome::ok(std::move(event));
}

Json initialState() { return encodeState(StreamState{}); }

bool terminal(const Json &event) {
  const Json *type = member(event, "type");
  return type != nullptr && type->is_string() && type->get<std::string>() == "message-end";
}

asio::awaitable<lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>> step(
    const Json &stateJson, const Json &event) {
  using Outcome = lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>;
  StreamState state = decodeState(stateJson);
  std::vector<schema::StreamEvent> events;
  const std::string type = event.value("type", "unknown");

  if (type == "message-start") {
    state.lifecycle = lifecycle::start(state.lifecycle);
  } else if (type == "content-delta") {
    const std::string id = std::to_string(static_cast<long long>(event["index"].get<double>()));
    const Json &content = event["delta"]["message"]["content"];
    if (content.contains("thinking")) {
      state.lifecycle = lifecycle::reasoningDelta(state.lifecycle, events, id, content["thinking"].get<std::string>());
    } else {
      state.lifecycle =
          lifecycle::textDelta(state.lifecycle, events, id, content.value("text", std::string()));
    }
  } else if (type == "content-end") {
    const std::string id = std::to_string(static_cast<long long>(event["index"].get<double>()));
    state.lifecycle = lifecycle::textEnd(lifecycle::reasoningEnd(state.lifecycle, events, id), events, id);
  } else if (type == "tool-plan-delta") {
    state.lifecycle = lifecycle::reasoningDelta(
        state.lifecycle, events, "tool-plan", event["delta"]["message"]["tool_plan"].get<std::string>(),
        Json{{"cohere", {{"toolPlan", true}}}});
  } else if (type == "tool-call-start" || type == "tool-call-delta") {
    const double index = event["index"].get<double>();
    const Json &call = event["delta"]["message"]["tool_calls"];
    tool_stream::Delta delta;
    if (call.contains("id")) delta.id = call["id"].get<std::string>();
    const Json &function = call["function"];
    if (function.contains("name")) delta.name = function["name"].get<std::string>();
    delta.text = function.value("arguments", std::string());
    auto outcome =
        tool_stream::appendOrStart("cohere-chat", state.tools, index, delta, "Cohere tool call is missing id or name");
    if (!outcome) co_return Outcome::err(outcome.error());
    state.tools = std::move(outcome).value().tools;
    events = std::move(outcome).value().events;
  } else if (type == "tool-call-end") {
    const double index = event["index"].get<double>();
    auto outcome = tool_stream::finish("cohere-chat", state.tools, index);
    if (!outcome) co_return Outcome::err(outcome.error());
    state.tools = std::move(outcome).value().tools;
    events = std::move(outcome).value().events;
  } else if (type == "message-end") {
    const auto finish = finishDetails(event["delta"]["finish_reason"].get<std::string>());
    if (finish.reason == schema::FinishReason::error) {
      const std::string body = lazycode::ai::utils::json::encodeJson(event);
      schema::Provider reason;
      reason.message = "Cohere Chat stopped with " + finish.raw.value_or("");
      reason.body = body;
      reason.code = lazycode::ai::utils::provider_codes::reportedCode(std::optional<std::string>(body), std::nullopt);
      reason.problem = finish.raw == "TIMEOUT" ? schema::ProviderProblem::internal : schema::ProviderProblem::unknown;
      co_return Outcome::err(schema::AIError{reason, std::nullopt});
    }
    auto pending = tool_stream::finishAll("cohere-chat", state.tools);
    if (!pending) co_return Outcome::err(pending.error());
    for (auto &pendingEvent : pending.value().events) events.push_back(std::move(pendingEvent));
    schema::Finish input;
    input.reason = finish.reason;
    input.detail = finish.detail;
    input.raw = finish.raw;
    if (event["delta"].contains("usage")) input.usage = mapUsage(event["delta"]["usage"]);
    state.tools = std::move(pending).value().tools;
    state.lifecycle = lifecycle::finish(state.lifecycle, events, std::move(input));
    state.finished = true;
  }
  co_return Outcome::ok(std::make_pair(encodeState(state), std::move(events)));
}

route::LanguageProtocol protocol() {
  route::LanguageProtocol out;
  out.id = "cohere-chat";
  out.nativeKeys = {"thinking"};
  out.body.from = fromRequest;
  out.stream.event = [](const std::string &frame) { return decodeEvent(frame); };
  out.stream.initial = [](const route::Request &) { return initialState(); };
  out.stream.step = [](const Json &state, const Json &event) { return step(state, event); };
  out.stream.terminal = terminal;
  return route::protocol::make(out);
}

}  // namespace lazycode::ai::protocols::cohere_chat
