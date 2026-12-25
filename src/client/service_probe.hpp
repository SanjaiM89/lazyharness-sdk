#pragma once

#include <asio.hpp>

#include <chrono>
#include <optional>
#include <string>

#include "client/service.hpp"
#include "client/service_timing.hpp"
#include "client/service_version.hpp"
#include "schema/codec.hpp"

namespace lazycode::client::service {

struct LocalService {
  Info info;
  Endpoint endpoint;
  std::optional<std::string> version;
  // "ready" | "waiting" | "failed"
  std::string state = "waiting";
  bool compatible = false;

  bool operator==(const LocalService &) const = default;
};

// What ensure() does with a registered service that answered: return it, keep
// polling while it starts, replace it because its version does not meet the
// requirement, or fail.
struct Decision {
  enum class Tag { replace, reuse, wait, fail };
  Tag tag = Tag::wait;
  // For replace: "handoff" when the service is ready, otherwise "clear".
  std::optional<std::string> pty;
  std::optional<std::string> error;

  bool operator==(const Decision &) const = default;
};

Decision decide(const LocalService &service, const DiscoverOptions &options);

// The default registration file. An empty XDG_STATE_HOME means unset, matching
// the XDG specification, so client and server resolve the same path.
std::string fallback();

// Whether two registrations describe the same service instance.
bool same(const Info &left, const Info &right);

// Create HTTP authentication headers for a service endpoint.
std::optional<std::string> authorizationHeader(const Endpoint &endpoint);

struct ServerInfo {
  std::string version;
  int64_t pid = 0;

  bool operator==(const ServerInfo &) const = default;
};

// Decodes the health response body, or nullopt when it is not valid Info.
std::optional<ServerInfo> decodeInfo(const schema::Json &input);

struct ProbeResult {
  std::optional<LocalService> service;
  bool timedOut = false;

  bool operator==(const ProbeResult &) const = default;
};

// Ask a registered owner for its health and classify the answer.
asio::awaitable<ProbeResult> probeResult(
    asio::any_io_executor executor, Info info,
    std::chrono::milliseconds timeout = std::chrono::milliseconds(defaultEnsureTiming.requestTimeout));

}  // namespace lazycode::client::service
