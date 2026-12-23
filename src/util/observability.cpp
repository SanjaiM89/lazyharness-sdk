#include "util/observability.hpp"

#include <string>

namespace lazycode::util::observability {

Layer makeLayer(platform::HttpClient &client, const Options &options) {
  const otlp::App app{
      .client = options.client.value_or("opencode"),
      .version = options.version.value_or("unknown"),
      .channel = options.channel.value_or("local"),
  };
  Layer layer;
  layer.minimumLogLevel = logging::minimumLogLevel();
  layer.loggers = logging::loggers(app.channel == "local", app.channel);
  if (!options.endpoint) return layer;

  const otlp::Resource resource = otlp::resource(app);
  const auto headers = otlp::parseHeaders(options.headers);
  layer.loggers.push_back(otlp::otlpLogger(client, *options.endpoint + "/v1/logs", resource, headers));
  layer.tracer.emplace(client, *options.endpoint + "/v1/traces", resource, headers);
  return layer;
}

}  // namespace lazycode::util::observability
