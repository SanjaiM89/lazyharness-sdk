#pragma once

#include <asio.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "platform/http_client.hpp"
#include "util/logging.hpp"
#include "util/result.hpp"

namespace lazycode::util::otlp {

struct Options {
  std::optional<std::string> endpoint;
  std::optional<std::string> headers;
};

struct App {
  std::string client = "opencode";
  std::string version = "unknown";
  std::string channel = "local";
};

struct Resource {
  std::string serviceName;
  std::string serviceVersion;
  std::map<std::string, std::string> attributes;
};

// "key=value,key2=value2"; the value keeps any further '=' characters.
std::map<std::string, std::string> parseHeaders(const std::optional<std::string> &value);

// OTEL_RESOURCE_ATTRIBUTES, percent-decoded; malformed input yields nothing.
std::map<std::string, std::string> resourceAttributes();

Resource resource(const App &app = {});

// Exports spans as OTLP JSON to <endpoint>/v1/traces.
class Tracer {
 public:
  Tracer(platform::HttpClient &client, std::string url, Resource resource,
         std::map<std::string, std::string> headers);

  // Runs `body` as one exported span. Arguments are copied into the
  // coroutine frame because awaitables are lazy.
  asio::awaitable<Result<void, std::string>> withSpan(std::string name,
                                                     std::function<asio::awaitable<void>()> body);

 private:
  asio::awaitable<Result<void, std::string>> exportSpan(std::string name, std::string traceId,
                                                       std::string spanId, uint64_t startNanos,
                                                       uint64_t endNanos);

  platform::HttpClient &client_;
  std::string url_;
  Resource resource_;
  std::map<std::string, std::string> headers_;
};

// Empty when no endpoint is configured.
std::optional<Tracer> tracer(platform::HttpClient &client, const Options &options, const App &app = {});

// A log sink that exports each record to <endpoint>/v1/logs as OTLP JSON.
// The export is posted on the client's executor and does not block the
// caller; `client` must outlive the sink's use.
logging::Sink otlpLogger(platform::HttpClient &client, std::string url, Resource resource,
                         std::map<std::string, std::string> headers);

}  // namespace lazycode::util::otlp
