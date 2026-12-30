#include "util/websocket_constructor.hpp"

namespace lazycode::util::websocket_constructor {

namespace {

NodeConstructorCall makeNodeConstructor(std::string_view url, const ConstructorInput &input,
                                        const std::optional<std::string> &selectedProxy) {
  const ClientOptions config = websocket_options::constructorOptions(input);
  bool withProtocols = false;
  if (std::holds_alternative<std::string>(config.protocols)) {
    withProtocols = !std::get<std::string>(config.protocols).empty();
  } else if (std::holds_alternative<std::vector<std::string>>(config.protocols)) {
    withProtocols = true;
  }
  return NodeConstructorCall{withProtocols, config.protocols,
                             NodeOptions{config.headers, nodeProxyAgent(url, selectedProxy), false}};
}

BunOptions makeBunConstructor(const ConstructorInput &input, const std::optional<std::string> &selectedProxy) {
  const ClientOptions config = websocket_options::constructorOptions(input);
  std::optional<std::string> proxyValue;
  if (selectedProxy && !selectedProxy->empty()) proxyValue = *selectedProxy;
  return BunOptions{config.headers, config.protocols, proxyValue};
}

}  // namespace

std::optional<ProxyAgent> nodeProxyAgent(std::string_view url, const std::optional<std::string> &selectedProxy) {
  if (!selectedProxy || selectedProxy->empty()) return std::nullopt;
  if (url.starts_with("wss:") || selectedProxy->starts_with("https:")) {
    return ProxyAgent{ProxyAgentKind::Https};
  }
  return ProxyAgent{ProxyAgentKind::Http};
}

NodeConstructorCall nodeConstructor(std::string_view url, const ConstructorInput &input, const Environment &environment) {
  return makeNodeConstructor(url, input, websocket_options::proxy(url, environment));
}

NodeConstructorCall nodeConstructor(std::string_view url, const ConstructorInput &input) {
  return makeNodeConstructor(url, input, websocket_options::proxy(url));
}

BunOptions bunConstructor(std::string_view url, const ConstructorInput &input, const Environment &environment) {
  return makeBunConstructor(input, websocket_options::proxy(url, environment));
}

BunOptions bunConstructor(std::string_view url, const ConstructorInput &input) {
  return makeBunConstructor(input, websocket_options::proxy(url));
}

WorkerdCall workerdConstructor(const ConstructorInput &input) {
  if (std::holds_alternative<ClientOptions>(input)) {
    return WorkerdCall{true, std::monostate{}};
  }
  return WorkerdCall{false, websocket_options::constructorOptions(input).protocols};
}

}  // namespace lazycode::util::websocket_constructor
