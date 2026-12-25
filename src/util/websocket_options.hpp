#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lazycode::util::websocket_options {

using Environment = std::map<std::string, std::string>;
using Protocols = std::variant<std::monostate, std::string, std::vector<std::string>>;

struct ClientOptions {
  std::optional<std::map<std::string, std::string>> headers;
  Protocols protocols;
  bool operator==(const ClientOptions &) const = default;
};

using ConstructorInput = std::variant<std::monostate, std::string, std::vector<std::string>, ClientOptions>;

// Selects the proxy for a ws/wss URL using protocol-specific, standard, then
// ALL_PROXY variables, skipping local hosts and NO_PROXY matches. Throws
// std::invalid_argument when the URL cannot be parsed, like new URL().
std::optional<std::string> proxy(std::string_view value, const Environment &environment);
std::optional<std::string> proxy(std::string_view value);

// Normalizes the WebSocket constructor's input shapes to handshake headers and
// protocols, preserving a bare string/array as protocols.
ClientOptions constructorOptions(const ConstructorInput &input);

}  // namespace lazycode::util::websocket_options
