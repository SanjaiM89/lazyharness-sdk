#include "util/observability.hpp"

#include <cctype>
#include <cstdlib>
#include <string>

namespace {

// The OTLP layer only accepts an absolute http(s)-style URL; a malformed
// endpoint falls back to the local loggers instead of failing startup.
bool validEndpoint(const std::string &endpoint) {
  const size_t schemeEnd = endpoint.find("://");
  if (schemeEnd == std::string::npos || schemeEnd == 0) return false;
  if (std::isalpha(static_cast<unsigned char>(endpoint[0])) == 0) return false;
  for (size_t index = 1; index < schemeEnd; ++index) {
    const unsigned char letter = static_cast<unsigned char>(endpoint[index]);
    if (std::isalnum(letter) == 0 && letter != '+' && letter != '-' && letter != '.') return false;
  }
  std::string rest = endpoint.substr(schemeEnd + 3);
  const size_t cut = rest.find_first_of("/?#");
  if (cut != std::string::npos) rest.resize(cut);
  if (rest.empty()) return false;
  for (const unsigned char letter : rest) {
    if (std::isspace(letter) != 0) return false;
  }
  return true;
}

}  // namespace

namespace lazycode::util::observability {

Options optionsFromEnv() {
  Options options;
  if (const char *endpoint = std::getenv("OTEL_EXPORTER_OTLP_ENDPOINT")) options.endpoint = endpoint;
  if (const char *headers = std::getenv("OTEL_EXPORTER_OTLP_HEADERS")) options.headers = headers;
  return options;
}

Layer makeLayer(platform::HttpClient &client) { return makeLayer(client, optionsFromEnv()); }

Layer makeLayer(platform::HttpClient &client, const Options &options) {
  const otlp::App app{
      .client = options.client.value_or("opencode"),
      .version = options.version.value_or("unknown"),
      .channel = options.channel.value_or("local"),
  };
  Layer layer;
  layer.minimumLogLevel = logging::minimumLogLevel();
  layer.loggers = logging::loggers(app.channel == "local", app.channel);
  if (!options.endpoint || !validEndpoint(*options.endpoint)) return layer;

  const otlp::Resource resource = otlp::resource(app);
  const auto headers = otlp::parseHeaders(options.headers);
  layer.loggers.push_back(otlp::otlpLogger(client, *options.endpoint + "/v1/logs", resource, headers));
  layer.tracer.emplace(client, *options.endpoint + "/v1/traces", resource, headers);
  return layer;
}

}  // namespace lazycode::util::observability
