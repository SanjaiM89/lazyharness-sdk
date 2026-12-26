#include <catch2/catch_test_macros.hpp>

#include <type_traits>

#include "schema/plugin_domains.hpp"
#include "schema/plugin_effect.hpp"
#include "schema/plugin_promise.hpp"

using namespace lazycode::schema;

namespace {

// Compile-time checks: the type-only plugin contracts exist with the expected
// shapes and reuse the shared schema records.
static_assert(std::is_same_v<plugin_effect::WorktreeCreateInput,
                             plugin_contracts::WorktreeCreateInput>);
static_assert(std::is_same_v<plugin_effect::ReferenceSource,
                             plugin_domains::ReferenceSource>);
static_assert(std::is_same_v<plugin_effect::EventStream,
                             lazycode::util::Stream<Json, Json>>);
static_assert(std::is_same_v<plugin_promise::RpcEventPayload, Json>);
static_assert(std::is_same_v<plugin_promise::ToolResult, tool::Result>);
static_assert(std::is_same_v<plugin_promise::ToolError, tool::Error>);
static_assert(std::is_same_v<plugin_effect::Effect<>, asio::awaitable<lazycode::Result<void, Json>>>);
static_assert(std::is_same_v<plugin_promise::Promise<int>, asio::awaitable<lazycode::Result<int, Json>>>);
static_assert(std::is_same_v<plugin_effect::PushHookPayload, plugin_domains::PushSend>);
static_assert(std::is_same_v<plugin_promise::PushHookPayload, plugin_domains::PushSend>);

}  // namespace

TEST_CASE("plugin domain contracts expose shared records and defaults") {
  plugin_effect::PushSend send;
  send.id = "p1";
  send.type = "plugin";
  send.title = "Title";
  REQUIRE(send.skip == false);
  REQUIRE(send.attention == false);

  plugin_domains::PushNotification notification;
  notification.id = "p1";
  notification.sessionID = "ses_1";
  notification.body = "done";
  REQUIRE_FALSE(notification.attention.has_value());

  plugin_domains::IntegrationOAuthMethod oauth;
  oauth.id = "oauth";
  oauth.label = "Sign in";
  plugin_domains::IntegrationMethod method = oauth;
  REQUIRE(std::holds_alternative<plugin_domains::IntegrationOAuthMethod>(method));

  plugin_domains::ProviderRecord record;
  record.provider.id = "openai";
  record.models["gpt"] = model::defaultInfo("openai", "gpt");
  REQUIRE(record.models.count("gpt") == 1);
  REQUIRE_FALSE(record.sourceConnection.has_value());

  plugin_effect::SessionRequestOptions options;
  options.temperature = 0.2;
  options.extra["service_tier"] = "fast";
  REQUIRE(options.temperature == 0.2);
  REQUIRE(options.extra.at("service_tier") == "fast");

  plugin_domains::SessionRetryDecision decision;
  REQUIRE_FALSE(decision.retry);
  plugin_domains::SessionIdleBackground background = plugin_domains::SessionIdleVideo{"ses_1", "/tmp/v.mp4"};
  REQUIRE(std::holds_alternative<plugin_domains::SessionIdleVideo>(background));
}

TEST_CASE("plugin domain editors keep upstream callback slots") {
  plugin_effect::AgentEditor agent;
  agent.list = [] { return std::vector<agent::Info>{}; };
  agent.get = [](const std::string &) -> std::optional<agent::Info> { return std::nullopt; };
  agent.default_ = [](std::optional<std::string>) {};
  agent.update = [](const std::string &, std::function<void(agent::Info &)>) {};
  agent.remove = [](const std::string &) {};
  REQUIRE(agent.list().empty());

  plugin_effect::MCPEditor mcp;
  mcp.list = [] {
    return std::vector<std::pair<std::string, mcp::ServerConfig>>{};
  };
  mcp.get = [](const std::string &) -> std::optional<mcp::ServerConfig> { return std::nullopt; };
  mcp.set = [](const std::string &, const mcp::ServerConfig &) {};
  mcp.update = [](const std::string &, std::function<void(mcp::ServerConfig &)>) {};
  mcp.remove = [](const std::string &) {};
  REQUIRE(mcp.list().empty());

  plugin_promise::WebSearchEditor search;
  search.default_.get = []() -> std::optional<plugin_promise::WebSearchDefault> {
    return std::string("exa");
  };
  REQUIRE(std::get<std::string>(*search.default_.get()) == "exa");

  plugin_effect::VcsDiffInput diff;
  diff.mode = vcs::Mode::branch;
  diff.context = 4;
  diff.maxOutputBytes = 1024;
  diff.untracked = vcs::Untracked::files;
  REQUIRE(diff.context == 4);
  REQUIRE(diff.untracked == vcs::Untracked::files);
}

TEST_CASE("plugin domain session hooks carry shared payloads") {
  plugin_domains::SessionPrompt prompt;
  prompt.sessionID = "ses_1";
  prompt.messageID = "msg_1";
  prompt.prompt.text = "hello";
  prompt.delivery = session_inbox::Delivery::queue;
  plugin_effect::SessionHookPayload payload = prompt;
  REQUIRE(std::get<plugin_domains::SessionPrompt>(payload).prompt.text == "hello");

  plugin_domains::SessionStep step;
  step.sessionID = "ses_1";
  step.first = true;
  step.messages.push_back({"note", "desc", std::nullopt});
  REQUIRE(step.messages.front().description == "desc");

  plugin_promise::ToolContext context;
  context.signal = std::stop_token{};
  context.codemode = true;
  REQUIRE(context.codemode);
  REQUIRE_FALSE(context.signal.stop_requested());
}
