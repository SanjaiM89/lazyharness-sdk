#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "util/websocket_constructor.hpp"

using namespace lazycode::util::websocket_constructor;

TEST_CASE("websocket constructor node options reject redirects and pick proxy agents", "[websocket-constructor]") {
  CHECK(nodeProxyAgent("ws://provider.test", std::nullopt) == std::nullopt);
  CHECK(nodeProxyAgent("ws://provider.test", std::string("")) == std::nullopt);
  CHECK(nodeProxyAgent("ws://provider.test", std::string("http://proxy.test")) ==
        std::optional<ProxyAgent>{ProxyAgent{ProxyAgentKind::Http}});
  CHECK(nodeProxyAgent("wss://provider.test", std::string("http://proxy.test")) ==
        std::optional<ProxyAgent>{ProxyAgent{ProxyAgentKind::Https}});
  CHECK(nodeProxyAgent("ws://provider.test", std::string("https://proxy.test")) ==
        std::optional<ProxyAgent>{ProxyAgent{ProxyAgentKind::Https}});
  CHECK(nodeProxyAgent("ws://provider.test", std::string("HTTPS://proxy.test")) ==
        std::optional<ProxyAgent>{ProxyAgent{ProxyAgentKind::Http}});

  const Environment environment{{"HTTPS_PROXY", "http://proxy.test"}};
  const ConstructorInput headers = ClientOptions{
      std::map<std::string, std::string>{{"authorization", "Bearer secret"}}, std::string("chat")};
  const auto call = nodeConstructor("wss://provider.test/responses", headers, environment);
  CHECK(call.withProtocols);
  CHECK(call.protocols == Protocols(std::string("chat")));
  CHECK(call.options.headers == std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"authorization", "Bearer secret"}}));
  CHECK(call.options.agent == std::optional<ProxyAgent>{ProxyAgent{ProxyAgentKind::Https}});
  CHECK_FALSE(call.options.followRedirects);

  const auto bare = nodeConstructor("ws://provider.test/responses", std::monostate{}, Environment{});
  CHECK_FALSE(bare.withProtocols);
  CHECK_FALSE(bare.options.headers.has_value());
  CHECK_FALSE(bare.options.agent.has_value());

  const auto emptyString = nodeConstructor("ws://provider.test/responses", std::string(""), Environment{});
  CHECK_FALSE(emptyString.withProtocols);
  CHECK(emptyString.protocols == Protocols(std::string("")));

  const auto emptyArray = nodeConstructor("ws://provider.test/responses", std::vector<std::string>{}, Environment{});
  CHECK(emptyArray.withProtocols);
  CHECK(emptyArray.protocols == Protocols(std::vector<std::string>{}));

  const auto noProtocolObject = nodeConstructor(
      "ws://provider.test/responses", ClientOptions{std::map<std::string, std::string>{{"x", "y"}}, std::monostate{}},
      Environment{});
  CHECK_FALSE(noProtocolObject.withProtocols);
  CHECK(noProtocolObject.options.headers.has_value());
}

TEST_CASE("websocket constructor bun and workerd options follow runtime capabilities", "[websocket-constructor]") {
  const ConstructorInput input = ClientOptions{
      std::map<std::string, std::string>{{"x-test", "1"}}, std::vector<std::string>{"chat"}};

  const Environment proxied{{"WSS_PROXY", "http://wss-proxy.test"}};
  const auto bun = bunConstructor("wss://provider.test/responses", input, proxied);
  CHECK(bun.headers == std::optional<std::map<std::string, std::string>>(std::map<std::string, std::string>{{"x-test", "1"}}));
  CHECK(bun.protocols == Protocols(std::vector<std::string>{"chat"}));
  CHECK(bun.proxy == std::optional<std::string>{"http://wss-proxy.test"});

  const Environment emptyProxy{{"WSS_PROXY", ""}};
  const auto noProxy = bunConstructor("wss://provider.test/responses", input, emptyProxy);
  CHECK_FALSE(noProxy.proxy.has_value());

  const auto local = bunConstructor("wss://localhost/responses", input, proxied);
  CHECK_FALSE(local.proxy.has_value());

  CHECK(workerdConstructor(std::monostate{}) == WorkerdCall{false, std::monostate{}});
  CHECK(workerdConstructor(std::string("chat")) == WorkerdCall{false, std::string("chat")});
  CHECK(workerdConstructor(std::vector<std::string>{"chat"}) ==
        WorkerdCall{false, std::vector<std::string>{"chat"}});
  CHECK(workerdConstructor(input).throwsTypeError);
  CHECK(workerdConstructor(ClientOptions{}).throwsTypeError);
}
