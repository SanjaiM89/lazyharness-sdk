#pragma once

#include <optional>
#include <string>
#include <vector>

#include "platform/http_client.hpp"
#include "util/logging.hpp"
#include "util/otlp.hpp"

namespace lazycode::util::observability {

struct Options {
  std::optional<std::string> endpoint;
  std::optional<std::string> headers;
  std::optional<std::string> client;
  std::optional<std::string> version;
  std::optional<std::string> channel;
};

// The composed logging and tracing layer: local loggers always, OTLP loggers
// and the tracer when an endpoint is configured. `client` must outlive it.
struct Layer {
  std::vector<logging::Sink> loggers;
  std::optional<otlp::Tracer> tracer;
  std::string minimumLogLevel;
};

// OTEL_EXPORTER_OTLP_ENDPOINT and OTEL_EXPORTER_OTLP_HEADERS, used when
// makeLayer is called without explicit options.
Options optionsFromEnv();

// Builds the layer with the environment endpoint/headers, like the upstream
// zero-argument `layer()`.
Layer makeLayer(platform::HttpClient &client);

// Builds the layer from explicit options; absent endpoints stay local-only.
Layer makeLayer(platform::HttpClient &client, const Options &options);

}  // namespace lazycode::util::observability
