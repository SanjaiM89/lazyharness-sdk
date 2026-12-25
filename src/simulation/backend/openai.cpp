#include "simulation/backend/openai.hpp"

#include <cmath>
#include <utility>

namespace lazycode::simulation::backend::openai {
namespace {

using Json = schema::Json;

std::string quote(const std::string &value) { return Json(value).dump(); }

std::string number(double value) {
  if (std::isfinite(value) && std::floor(value) == value && value >= -9e15 && value <= 9e15) {
    return std::to_string(static_cast<long long>(value));
  }
  return Json(value).dump();
}

std::string frame(const std::string &payload) { return "data: " + payload + "\n\n"; }

std::string frameJson(const Json &payload) { return frame(payload.dump()); }

std::string finishReasonWire(FinishReason reason) {
  switch (reason) {
    case FinishReason::stop: return "stop";
    case FinishReason::toolCalls: return "tool_calls";
    case FinishReason::length: return "length";
    case FinishReason::contentFilter: return "content_filter";
  }
  return "stop";
}

std::string frameEvent(const ProviderResponseEvent &event) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, TextDelta>) {
          return frame("{\"choices\":[{\"delta\":{\"content\":" + quote(item.text) + "}}]}");
        } else if constexpr (std::is_same_v<T, ReasoningDelta>) {
          return frame("{\"choices\":[{\"delta\":{\"reasoning_content\":" + quote(item.text) + "}}]}");
        } else if constexpr (std::is_same_v<T, ToolInputStart>) {
          return frame("{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":" + number(item.index) + ",\"id\":" +
                       quote(item.id) + ",\"function\":{\"name\":" + quote(item.name) +
                       ",\"arguments\":\"\"}}]}}]}");
        } else if constexpr (std::is_same_v<T, ToolInputDelta>) {
          return frame("{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":" + number(item.index) +
                       ",\"function\":{\"arguments\":" + quote(item.text) + "}}]}}]}");
        } else if constexpr (std::is_same_v<T, ToolCallItem>) {
          return frame("{\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":" + number(item.index) + ",\"id\":" +
                       quote(item.id) + ",\"function\":{\"name\":" + quote(item.name) + ",\"arguments\":" +
                       quote(item.input.dump()) + "}}]}}]}");
        } else if constexpr (std::is_same_v<T, RawItem>) {
          return frameJson(item.chunk);
        } else {
          return frame("{\"choices\":[{\"delta\":{},\"finish_reason\":" + quote(finishReasonWire(item.reason)) + "}]}");
        }
      },
      event);
}

}  // namespace

network::Route route(Provider provider) {
  return network::Route{
      [provider = std::move(provider)](const network::Request &request,
                                       const network::Url &url) -> asio::awaitable<network::MatchResult> {
        if (request.method != "POST") co_return network::MatchResult::pass();
        if (url.origin() + url.pathname() != std::string(DEFAULT_BASE_URL) + std::string(PATH)) {
          co_return network::MatchResult::pass();
        }
        Json body = Json::object();
        if (request.body) {
          try {
            body = Json::parse(*request.body);
          } catch (...) {
            co_return network::MatchResult::fail(network::TransportError{
                "Simulation received an invalid OpenAI request body"});
          }
        }
        if (!provider) {
          co_return network::MatchResult::fail(network::TransportError{
              "Simulation received an invalid OpenAI request body"});
        }
        auto events = provider(ProviderRequest{url.toString(), std::move(body)});
        std::string payload;
        while (true) {
          auto item = co_await events.next();
          if (!item) {
            co_return network::MatchResult::fail(network::TransportError{item.error().message});
          }
          if (!item->has_value()) break;
          payload += frameEvent(**item);
        }
        payload += "data: [DONE]\n\n";
        network::Response response;
        response.status = 200;
        response.headers["content-type"] = "text/event-stream";
        response.body = std::move(payload);
        co_return network::MatchResult::ok(std::move(response));
      }};
}

}  // namespace lazycode::simulation::backend::openai
