#include "util/otlp.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/run_id.hpp"
#include "util/uuid.hpp"

namespace lazycode::util::otlp {
namespace {

using Json = nlohmann::json;

std::string percentDecode(const std::string &value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '%' && index + 2 < value.size()) {
      try {
        out += static_cast<char>(std::stoi(value.substr(index + 1, 2), nullptr, 16));
        index += 2;
        continue;
      } catch (const std::exception &) {
      }
    }
    out += value[index];
  }
  return out;
}

uint64_t nowNanos() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::system_clock::now().time_since_epoch())
                                   .count());
}

// Hex digits of a UUID, cut to a trace (32) or span (16) id length.
std::string hexId(const std::string &uuidText, size_t length) {
  std::string hex;
  for (const char character : uuidText) {
    if (std::isxdigit(static_cast<unsigned char>(character))) {
      hex += static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
  }
  hex.resize(std::min(length, hex.size()), '0');
  return hex;
}

Json attributeList(const std::map<std::string, std::string> &attributes) {
  Json list = Json::array();
  for (const auto &[key, value] : attributes) {
    list.push_back({{"key", key}, {"value", {{"stringValue", value}}}});
  }
  return list;
}

int severityNumber(const std::string &level) {
  std::string upper;
  for (const char character : level) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
  if (upper == "TRACE") return 1;
  if (upper == "DEBUG") return 5;
  if (upper == "WARN") return 13;
  if (upper == "ERROR") return 17;
  if (upper == "FATAL") return 21;
  return 9;  // INFO
}

asio::awaitable<void> exportLog(platform::HttpClient &client, std::string url, Resource resource,
                                std::map<std::string, std::string> headers, logging::Record record) {
  std::map<std::string, std::string> attributes = resource.attributes;
  attributes["service.name"] = resource.serviceName;
  attributes["service.version"] = resource.serviceVersion;
  const Json payload = {
      {"resourceLogs", Json::array({{
          {"resource", {{"attributes", attributeList(attributes)}}},
          {"scopeLogs", Json::array({{
              {"logRecords", Json::array({{
                  {"timeUnixNano", std::to_string(nowNanos())},
                  {"severityNumber", severityNumber(record.level)},
                  {"severityText", record.level},
                  {"body", {{"stringValue", record.message.is_string() ? record.message.get<std::string>()
                                                                      : record.message.dump()}}},
                  {"attributes", Json::array()},
              }})},
          }})},
      }})},
  };
  platform::HttpRequest request;
  request.method = "POST";
  request.url = std::move(url);
  request.headers["content-type"] = "application/json";
  for (const auto &[key, value] : headers) request.headers[key] = value;
  request.body = payload.dump();
  co_await client.execute(std::move(request));
}

}  // namespace

std::map<std::string, std::string> parseHeaders(const std::optional<std::string> &value) {
  std::map<std::string, std::string> headers;
  if (!value) return headers;
  size_t cursor = 0;
  while (true) {
    const size_t comma = value->find(',', cursor);
    const std::string entry =
        value->substr(cursor, comma == std::string::npos ? std::string::npos : comma - cursor);
    const size_t equals = entry.find('=');
    if (equals == std::string::npos) {
      if (!entry.empty()) headers[entry] = "";
    } else {
      headers[entry.substr(0, equals)] = entry.substr(equals + 1);
    }
    if (comma == std::string::npos) break;
    cursor = comma + 1;
  }
  return headers;
}

std::map<std::string, std::string> resourceAttributes() {
  const char *value = std::getenv("OTEL_RESOURCE_ATTRIBUTES");
  if (value == nullptr || *value == '\0') return {};
  const std::string text(value);
  std::vector<std::pair<std::string, std::string>> entries;
  size_t cursor = 0;
  while (true) {
    const size_t comma = text.find(',', cursor);
    const std::string entry = text.substr(cursor, comma == std::string::npos ? std::string::npos : comma - cursor);
    const size_t equals = entry.find('=');
    if (equals == std::string::npos || equals < 1) return {};
    entries.emplace_back(entry.substr(0, equals), entry.substr(equals + 1));
    if (comma == std::string::npos) break;
    cursor = comma + 1;
  }
  std::map<std::string, std::string> attributes;
  for (const auto &[key, entry] : entries) attributes[percentDecode(key)] = percentDecode(entry);
  return attributes;
}

Resource resource(const App &app) {
  Resource result;
  result.serviceName = "opencode";
  result.serviceVersion = app.version;
  result.attributes = resourceAttributes();
  result.attributes["deployment.environment.name"] = app.channel;
  result.attributes["opencode.client"] = app.client;
  result.attributes["opencode.run"] = runID();
  result.attributes["service.instance.id"] = runID();
  return result;
}

Tracer::Tracer(platform::HttpClient &client, std::string url, Resource resource,
               std::map<std::string, std::string> headers)
    : client_(client), url_(std::move(url)), resource_(std::move(resource)), headers_(std::move(headers)) {}

asio::awaitable<Result<void, std::string>> Tracer::withSpan(std::string name,
                                                           std::function<asio::awaitable<void>()> body) {
  const std::string traceId = hexId(uuid(), 32);
  const std::string spanId = hexId(uuid(), 16);
  const uint64_t start = nowNanos();
  co_await body();
  const uint64_t end = nowNanos();
  co_return co_await exportSpan(std::move(name), traceId, spanId, start, end);
}

asio::awaitable<Result<void, std::string>> Tracer::exportSpan(std::string name, std::string traceId,
                                                              std::string spanId, uint64_t startNanos,
                                                              uint64_t endNanos) {
  using Export = Result<void, std::string>;
  std::map<std::string, std::string> attributes = resource_.attributes;
  attributes["service.name"] = resource_.serviceName;
  attributes["service.version"] = resource_.serviceVersion;

  const Json span = {
      {"name", std::move(name)},
      {"traceId", std::move(traceId)},
      {"spanId", std::move(spanId)},
      {"kind", 1},
      {"startTimeUnixNano", std::to_string(startNanos)},
      {"endTimeUnixNano", std::to_string(endNanos)},
      {"attributes", Json::array()},
  };
  const Json payload = {
      {"resourceSpans", Json::array({{
          {"resource", {{"attributes", attributeList(attributes)}}},
          {"scopeSpans", Json::array({{{"spans", Json::array({span})}}})},
      }})},
  };

  platform::HttpRequest request;
  request.method = "POST";
  request.url = url_;
  request.headers["content-type"] = "application/json";
  for (const auto &[key, value] : headers_) request.headers[key] = value;
  request.body = payload.dump();

  auto response = co_await client_.execute(std::move(request));
  if (!response) co_return Export::err(response.error());
  if (response->status < 200 || response->status >= 300) {
    co_return Export::err("OTLP export failed with status " + std::to_string(response->status));
  }
  co_return Export::ok();
}

std::optional<Tracer> tracer(platform::HttpClient &client, const Options &options, const App &app) {
  if (!options.endpoint) return std::nullopt;
  return Tracer(client, *options.endpoint + "/v1/traces", resource(app), parseHeaders(options.headers));
}

logging::Sink otlpLogger(platform::HttpClient &client, std::string url, Resource resource,
                         std::map<std::string, std::string> headers) {
  const asio::any_io_executor executor = client.executor();
  return [&client, executor, url = std::move(url), resource = std::move(resource),
          headers = std::move(headers)](const logging::Record &record) {
    asio::co_spawn(executor, exportLog(client, url, resource, headers, record), asio::detached);
  };
}

}  // namespace lazycode::util::otlp
