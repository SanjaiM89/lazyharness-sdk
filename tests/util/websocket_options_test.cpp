#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "util/websocket_options.hpp"

using namespace lazycode::util::websocket_options;

TEST_CASE("uses protocol-specific and standard proxy variables", "[websocket-options]") {
  CHECK(proxy("wss://provider.test/responses", {{"WSS_PROXY", "http://wss-proxy.test"}, {"HTTPS_PROXY", "http://https-proxy.test"}}) ==
        std::optional<std::string>{"http://wss-proxy.test"});
  CHECK(proxy("wss://provider.test/responses", {{"HTTPS_PROXY", "http://https-proxy.test"}}) ==
        std::optional<std::string>{"http://https-proxy.test"});
  CHECK(proxy("ws://provider.test/responses", {{"HTTP_PROXY", "http://http-proxy.test"}}) ==
        std::optional<std::string>{"http://http-proxy.test"});
  CHECK(proxy("ws://provider.test/responses", {{"ALL_PROXY", "http://all-proxy.test"}}) ==
        std::optional<std::string>{"http://all-proxy.test"});

  CHECK(proxy("wss://provider.test/responses", {{"WS_PROXY", "http://wrong-protocol.test"}, {"HTTPS_PROXY", "http://https-proxy.test"}}) ==
        std::optional<std::string>{"http://https-proxy.test"});
  CHECK(proxy("ws://provider.test/responses", {{"WSS_PROXY", "http://wrong-protocol.test"}, {"ALL_PROXY", "http://all-proxy.test"}}) ==
        std::optional<std::string>{"http://all-proxy.test"});
  CHECK_FALSE(proxy("ws://provider.test/responses", {{"HTTPS_PROXY", "http://https-proxy.test"}}));
  CHECK(proxy("ws://provider.test/responses", {{"http_proxy", "http://lower.test"}}) ==
        std::optional<std::string>{"http://lower.test"});
  CHECK(proxy("ws://provider.test/responses", {{"HTTP_PROXY", ""}}) == std::optional<std::string>{""});
  CHECK(proxy("ws://127.0.0.1/responses", {{"HTTP_PROXY", "http://http-proxy.test"}}) == std::nullopt);
  CHECK(proxy("ws://localhost/responses", {{"ALL_PROXY", "http://all-proxy.test"}}) == std::nullopt);
  CHECK(proxy("wss://[::1]:3000/responses", {{"HTTPS_PROXY", "http://https-proxy.test"}}) ==
        std::optional<std::string>{"http://https-proxy.test"});
  CHECK_THROWS_AS(proxy("not a url", {{"ALL_PROXY", "http://all-proxy.test"}}), std::invalid_argument);
}

TEST_CASE("respects no-proxy hosts, domains, ports, and wildcards", "[websocket-options]") {
  const Environment environment{{"HTTPS_PROXY", "http://proxy.test"}};
  auto withNoProxy = [&](const std::string &noProxy) {
    Environment copy = environment;
    copy["NO_PROXY"] = noProxy;
    return copy;
  };
  CHECK(proxy("wss://provider.test/responses", withNoProxy("provider.test")) == std::nullopt);
  CHECK(proxy("wss://api.provider.test/responses", withNoProxy(".provider.test")) == std::nullopt);
  CHECK(proxy("wss://provider.test:8443/responses", withNoProxy("provider.test:443")) ==
        std::optional<std::string>{"http://proxy.test"});
  CHECK(proxy("wss://provider.test/responses", withNoProxy("*")) == std::nullopt);

  CHECK(proxy("wss://api.provider.test/responses", withNoProxy("*.provider.test")) == std::nullopt);
  CHECK(proxy("wss://provider.test/responses", withNoProxy("other.test, provider.test")) == std::nullopt);
  CHECK(proxy("wss://provider.test/responses", withNoProxy("provider.test:443")) == std::nullopt);
  CHECK(proxy("wss://provider.test:8443/responses", withNoProxy("provider.test:8443")) == std::nullopt);
  CHECK(proxy("ws://provider.test/responses", withNoProxy("provider.test:80")) == std::nullopt);
  CHECK(proxy("ws://provider.test/responses", withNoProxy("provider.test:443")) == std::nullopt);
  CHECK(proxy("wss://provider.test/responses", withNoProxy("")) ==
        std::optional<std::string>{"http://proxy.test"});
  CHECK(proxy("wss://provider.test/responses", {{"HTTPS_PROXY", "http://proxy.test"}, {"NO_PROXY", ""}}) ==
        std::optional<std::string>{"http://proxy.test"});
  CHECK(proxy("wss://api.provider.test/responses", {{"HTTPS_PROXY", "http://proxy.test"}, {"no_proxy", ".provider.test"}}) ==
        std::nullopt);
  CHECK(proxy("wss://provider.test/responses", {{"HTTPS_PROXY", "http://proxy.test"}, {"NO_PROXY", "other.test"}}) ==
        std::optional<std::string>{"http://proxy.test"});
}

TEST_CASE("websocket constructor options preserve protocol and header inputs", "[websocket-options]") {
  CHECK(constructorOptions(std::monostate{}) == ClientOptions{});
  CHECK(constructorOptions(std::string("chat")) == ClientOptions{std::nullopt, std::string("chat")});
  CHECK(constructorOptions(std::vector<std::string>{"chat", "superchat"}) ==
        ClientOptions{std::nullopt, std::vector<std::string>{"chat", "superchat"}});

  const ClientOptions object{std::map<std::string, std::string>{{"Authorization", "Bearer secret"}},
                             std::vector<std::string>{"chat"}};
  CHECK(constructorOptions(object) == object);
  const ClientOptions stringProtocols{std::nullopt, std::string("chat")};
  CHECK(constructorOptions(stringProtocols) == stringProtocols);
  const ClientOptions emptyHeaders{std::map<std::string, std::string>{}, std::monostate{}};
  CHECK(constructorOptions(emptyHeaders) == emptyHeaders);
}
