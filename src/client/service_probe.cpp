#include "client/service_probe.hpp"

#include <cstdlib>
#include <filesystem>
#include <string_view>

#include "platform/http_client.hpp"
#include "util/base64.hpp"

namespace lazycode::client::service {
namespace {

namespace fs = std::filesystem;

Decision fail(std::string message) {
  Decision decision;
  decision.tag = Decision::Tag::fail;
  decision.error = std::move(message);
  return decision;
}

std::string homeDirectory() {
  const char *home = std::getenv("HOME");
  return home ? std::string(home) : std::string();
}

std::string resolveInfoUrl(const std::string &base) {
  const auto schemeEnd = base.find("://");
  if (schemeEnd == std::string::npos) return base + "/api/info";
  const auto pathStart = base.find('/', schemeEnd + 3);
  const std::string origin = pathStart == std::string::npos ? base : base.substr(0, pathStart);
  return origin + "/api/info";
}

}  // namespace

Decision decide(const LocalService &service, const DiscoverOptions &options) {
  if (!matchesVersion(service.version, options)) {
    Decision decision;
    decision.tag = Decision::Tag::replace;
    decision.pty = service.state == "ready" ? "handoff" : "clear";
    return decision;
  }
  if (!service.compatible) {
    return fail("Background service uses an incompatible health protocol. Update this client or explicitly restart "
                "the service.");
  }
  if (service.state == "ready") {
    Decision decision;
    decision.tag = Decision::Tag::reuse;
    return decision;
  }
  if (service.state == "failed") return fail("Background service failed to start");
  Decision decision;
  decision.tag = Decision::Tag::wait;
  return decision;
}

std::string fallback() {
  const char *configured = std::getenv("XDG_STATE_HOME");
  const fs::path stateRoot =
      (configured && *configured) ? fs::path(configured) : fs::path(homeDirectory()) / ".local" / "state";
  return (stateRoot / "opencode" / "service.json").string();
}

bool same(const Info &left, const Info &right) {
  return left.id == right.id && left.version == right.version && left.url == right.url && left.pid == right.pid;
}

std::optional<std::string> authorizationHeader(const Endpoint &endpoint) {
  if (!endpoint.auth) return std::nullopt;
  const std::string raw = endpoint.auth->username + ":" + endpoint.auth->password;
  const auto bytes = std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(raw.data()), raw.size());
  return "Basic " + util::bytesToBase64(bytes);
}

std::optional<ServerInfo> decodeInfo(const schema::Json &input) {
  if (!input.is_object()) return std::nullopt;
  const auto version = input.find("version");
  if (version == input.end() || !version->is_string()) return std::nullopt;
  const auto pid = input.find("pid");
  if (pid == input.end() || !pid->is_number()) return std::nullopt;
  const double value = pid->get<double>();
  if (value < 0 || static_cast<double>(static_cast<int64_t>(value)) != value) return std::nullopt;
  return ServerInfo{version->get<std::string>(), static_cast<int64_t>(value)};
}

asio::awaitable<ProbeResult> probeResult(asio::any_io_executor executor, Info info,
                                         std::chrono::milliseconds timeout) {
  Endpoint endpoint{info.url, std::nullopt};
  if (info.password) endpoint.auth = EndpointAuth{"basic", "opencode", *info.password};
  platform::HttpRequest request;
  request.method = "GET";
  request.url = resolveInfoUrl(info.url);
  if (const auto header = authorizationHeader(endpoint)) request.headers["authorization"] = *header;

  platform::HttpOptions options;
  options.timeout = timeout;
  platform::HttpClient client(executor);
  const auto response = co_await client.execute(std::move(request), options);
  if (!response.hasValue()) {
    co_return ProbeResult{std::nullopt, response.error() == "Timed out"};
  }
  const auto &http = response.value();
  if (http.status == 404) {
    co_return ProbeResult{LocalService{info, endpoint, info.version, "ready", false}, false};
  }
  schema::Json body = nullptr;
  try {
    body = schema::Json::parse(http.body);
  } catch (...) {
    co_return ProbeResult{std::nullopt, false};
  }
  const auto serverInfo = decodeInfo(body);
  if (!serverInfo) co_return ProbeResult{std::nullopt, false};
  if (serverInfo->pid != info.pid) co_return ProbeResult{std::nullopt, false};
  if (info.version && serverInfo->version != *info.version) co_return ProbeResult{std::nullopt, false};
  const std::string state = (http.status >= 200 && http.status < 300) ? "ready"
                            : http.status == 500                         ? "failed"
                                                                         : "waiting";
  co_return ProbeResult{LocalService{info, endpoint, serverInfo->version, state, true}, false};
}

}  // namespace lazycode::client::service
