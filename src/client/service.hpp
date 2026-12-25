#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace lazycode::client::service {

// Connection details for a local OpenCode service.
struct EndpointAuth {
  std::string type = "basic";
  std::string username;
  std::string password;

  bool operator==(const EndpointAuth &) const = default;
};

struct Endpoint {
  std::string url;
  std::optional<EndpointAuth> auth;

  bool operator==(const Endpoint &) const = default;
};

// Required exact service version or compatibility predicate.
struct VersionRequirement {
  std::optional<std::string> exact;
  std::function<bool(const std::string &)> predicate;

  static VersionRequirement exactVersion(std::string value);
  static VersionRequirement matches(std::function<bool(const std::string &)> fn);
};

struct DiscoverOptions {
  std::optional<std::string> file;
  std::optional<VersionRequirement> version;
};

// After SIGTERM, a service has this many milliseconds to tear down before it
// reports what is stuck and exits.
inline constexpr int64_t shutdownDeadline = 10'000;
// Milliseconds a service then takes to flush its logs before it exits.
inline constexpr int64_t shutdownLogFlush = 1'500;

// Contents of the local service registration file.
struct Info {
  std::optional<std::string> id;
  std::optional<std::string> version;
  std::string url;
  int pid = 0;
  std::optional<std::string> password;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::client::service
