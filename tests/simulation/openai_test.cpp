#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

#include "simulation/backend/network.hpp"
#include "simulation/backend/openai.hpp"
#include "support/awaitable.hpp"

namespace net = lazycode::simulation::network;
namespace oa = lazycode::simulation::backend::openai;
using lazycode::protocol::simulation::backend::FinishReason;
using lazycode::protocol::simulation::backend::TextDelta;
using lazycode::protocol::simulation::backend::ToolInputDelta;
using lazycode::protocol::simulation::backend::ToolInputStart;

namespace {

oa::Provider returning(std::vector<oa::ProviderResponseEvent> events) {
  return [events = std::move(events)](const oa::ProviderRequest &) {
    return lazycode::util::fromArray<oa::ProviderResponseEvent, oa::ProviderDisconnectedError>(events);
  };
}

net::Request postRequest(const std::string &urlText, const std::string &body) {
  net::Request request;
  request.method = "POST";
  request.url = urlText;
  request.body = body;
  return request;
}

}  // namespace

TEST_CASE("encodes every simulated provider event as OpenAI SSE", "[simulation-openai]") {
  const auto provider = returning({TextDelta{"Hello "}, TextDelta{"from Drive"}, oa::Finish{FinishReason::stop}});
  const std::string urlText = std::string(oa::DEFAULT_BASE_URL) + std::string(oa::PATH);
  const auto url = net::Url::parse(urlText);
  REQUIRE(url.has_value());
  const auto matched = runAwaitable(oa::route(provider).match(postRequest(urlText, R"({"model":"gpt-5"})"), *url));
  REQUIRE(matched.matched);
  REQUIRE(matched.response.has_value());
  REQUIRE(matched.response->status == 200);
  REQUIRE(matched.response->headers.at("content-type") == "text/event-stream");
  REQUIRE(matched.response->body ==
          "data: {\"choices\":[{\"delta\":{\"content\":\"Hello \"}}]}\n\n"
          "data: {\"choices\":[{\"delta\":{\"content\":\"from Drive\"}}]}\n\n"
          "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"stop\"}]}\n\n"
          "data: [DONE]\n\n");
}

TEST_CASE("encodes provider-neutral partial tool input as OpenAI deltas", "[simulation-openai]") {
  const auto provider = returning({ToolInputStart{0, "call_lookup", "lookup"},
                                   ToolInputDelta{0, R"({"query":)"},
                                   ToolInputDelta{0, R"("OpenCode"})"},
                                   oa::Finish{FinishReason::toolCalls}});
  const std::string urlText = std::string(oa::DEFAULT_BASE_URL) + std::string(oa::PATH);
  const auto url = net::Url::parse(urlText);
  REQUIRE(url.has_value());
  const auto matched = runAwaitable(oa::route(provider).match(postRequest(urlText, R"({"model":"gpt-5"})"), *url));
  REQUIRE(matched.matched);
  REQUIRE(matched.response.has_value());
  REQUIRE(matched.response->body ==
          "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_lookup\",\"function\":{\"name\":"
          "\"lookup\",\"arguments\":\"\"}}]}}]}\n\n"
          "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"{\\\"query\\\":\"}}]}}]}\n\n"
          "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"\\\"OpenCode\\\"}\"}}]}}]}\n\n"
          "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"tool_calls\"}]}\n\n"
          "data: [DONE]\n\n");
}

TEST_CASE("rejects malformed intercepted OpenAI JSON as an HTTP client error", "[simulation-openai]") {
  const auto provider = returning({});
  const std::string urlText = std::string(oa::DEFAULT_BASE_URL) + std::string(oa::PATH);
  const auto url = net::Url::parse(urlText);
  REQUIRE(url.has_value());
  const auto matched = runAwaitable(oa::route(provider).match(postRequest(urlText, "{"), *url));
  REQUIRE(matched.matched);
  REQUIRE_FALSE(matched.response.has_value());
  REQUIRE(matched.error.has_value());
  REQUIRE(matched.error->description == "Simulation received an invalid OpenAI request body");
}
