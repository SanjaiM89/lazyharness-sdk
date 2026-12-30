#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "util/websocket_options.hpp"

namespace lazycode::util::websocket_constructor {

using websocket_options::ClientOptions;
using websocket_options::ConstructorInput;
using websocket_options::Environment;
using websocket_options::Protocols;
using websocket_options::proxy;

// The proxy agent kind selected for a Node WebSocket handshake.
enum class ProxyAgentKind { Http, Https };
struct ProxyAgent {
  ProxyAgentKind kind = ProxyAgentKind::Http;
  bool operator==(const ProxyAgent &) const = default;
};

// An empty or absent proxy selects no agent. wss destinations and https proxy
// URLs use the HTTPS agent; everything else uses the HTTP agent.
std::optional<ProxyAgent> nodeProxyAgent(std::string_view url, const std::optional<std::string> &selectedProxy);

struct NodeOptions {
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<ProxyAgent> agent;
  bool followRedirects = false;
  bool operator==(const NodeOptions &) const = default;
};

struct NodeConstructorCall {
  bool withProtocols = false;
  Protocols protocols;
  NodeOptions options;
  bool operator==(const NodeConstructorCall &) const = default;
};

// Node's WebSocket constructor receives the normalized headers, proxy agent
// and redirect rejection. Protocols are passed as a separate argument only
// when truthy (a non-empty string or any array).
NodeConstructorCall nodeConstructor(std::string_view url, const ConstructorInput &input, const Environment &environment);
NodeConstructorCall nodeConstructor(std::string_view url, const ConstructorInput &input);

struct BunOptions {
  std::optional<std::map<std::string, std::string>> headers;
  Protocols protocols;
  std::optional<std::string> proxy;
  bool operator==(const BunOptions &) const = default;
};

// Bun's WebSocket constructor receives handshake headers, protocols and a
// proxy only when the environment selects a non-empty one.
BunOptions bunConstructor(std::string_view url, const ConstructorInput &input, const Environment &environment);
BunOptions bunConstructor(std::string_view url, const ConstructorInput &input);

struct WorkerdCall {
  bool throwsTypeError = false;
  Protocols protocols;
  bool operator==(const WorkerdCall &) const = default;
};

// workerd exposes the standard global WebSocket constructor directly, which
// accepts protocols but rejects an options object carrying handshake headers.
WorkerdCall workerdConstructor(const ConstructorInput &input);

}  // namespace lazycode::util::websocket_constructor
