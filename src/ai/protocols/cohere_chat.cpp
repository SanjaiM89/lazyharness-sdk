#include "ai/protocols/cohere_chat.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"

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
  if (!input.contains("thinking") || input["thinking"].is_null()) return OptionsOutcome::ok(out);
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
  if (thinking.contains("tokenBudget") && !thinking["tokenBudget"].is_null()) {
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
                                             {"arguments", utils::json::encodeJson(input)}}}});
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

route::LanguageProtocol protocol() {
  route::LanguageProtocol out;
  out.id = "cohere-chat";
  out.nativeKeys = {"thinking"};
  out.body.from = fromRequest;
  return out;
}

api::LanguageApi api() {
  route::HttpInput input;
  input.name = "cohere-chat";
  input.protocol = protocol();
  input.path = route::endpoint::path<route::WireJson, route::Request>(std::string("/chat"));
  input.framing = route::framing::sse;
  auto out = route::http(std::move(input));
  out.host.baseURL = api::BaseURL(std::string(DEFAULT_BASE_URL));
  return out;
}

}  // namespace lazycode::ai::protocols::cohere_chat
