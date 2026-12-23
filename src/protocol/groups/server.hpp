#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// The pairing link path; `:code` is the single-use code.
inline constexpr std::string_view PAIRING_CONNECT_PATH = "/auth/connect/:code";

struct ServerInfoCapabilities {
  std::optional<bool> persistentPty;

  bool operator==(const ServerInfoCapabilities &) const = default;
};

struct ServerInfo {
  struct Paths {
    std::string tmp;

    bool operator==(const Paths &) const = default;
  };

  std::string version;
  // 0 means the runtime has no OS process identity.
  int pid = 0;
  // The machine's name, absent where the runtime has none.
  std::optional<std::string> hostname;
  std::vector<std::string> urls;
  Paths paths;
  // Optional at every level so clients still decode servers that predate a
  // capability.
  std::optional<ServerInfoCapabilities> capabilities;

  bool operator==(const ServerInfo &) const = default;
};

struct PairingCode {
  std::string code;
  // Upstream's wire name is expires_in.
  int expiresIn = 0;

  bool operator==(const PairingCode &) const = default;
};

struct PairingSession {
  std::string token;

  bool operator==(const PairingSession &) const = default;
};

// Whether a request URL's pathname is a pairing connect link.
bool isPairingConnectURL(std::string_view pathname);

// server.server: the server identity and pairing routes.
Group makeServerGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::ServerInfo> {
  static lazycode::protocol::groups::ServerInfo decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::ServerInfo &value);
};

template <>
struct Codec<lazycode::protocol::groups::PairingCode> {
  static lazycode::protocol::groups::PairingCode decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::PairingCode &value);
};

template <>
struct Codec<lazycode::protocol::groups::PairingSession> {
  static lazycode::protocol::groups::PairingSession decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::PairingSession &value);
};

}  // namespace lazycode::schema
