#include "ai/schema/options.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace lazycode::ai::schema {

namespace {

std::optional<Json> mergeRecords(const std::vector<std::optional<Json>> &items) {
  std::vector<Json> defined;
  for (const auto &item : items) {
    if (item) defined.push_back(*item);
  }
  if (defined.empty()) return std::nullopt;
  if (defined.size() == 1) return defined[0];
  Json result = Json::object();
  for (const auto &item : defined) {
    if (!item.is_object()) continue;
    for (const auto &[key, value] : item.items()) {
      const auto existing = result.find(key);
      if (existing != result.end() && existing->is_object() && value.is_object()) {
        std::vector<std::optional<Json>> nested;
        nested.emplace_back(std::in_place, *existing);
        nested.emplace_back(std::in_place, value);
        result[key] = *mergeRecords(nested);
      } else {
        result[key] = value;
      }
    }
  }
  if (result.empty()) return std::nullopt;
  return result;
}

std::optional<std::map<std::string, std::string>> mergeStringRecords(
    const std::vector<std::optional<std::map<std::string, std::string>>> &items) {
  std::vector<std::map<std::string, std::string>> defined;
  for (const auto &item : items) {
    if (item) defined.push_back(*item);
  }
  if (defined.empty()) return std::nullopt;
  if (defined.size() == 1) return defined[0];
  std::map<std::string, std::string> result;
  for (const auto &item : defined) result.insert(item.begin(), item.end());
  if (result.empty()) return std::nullopt;
  return result;
}

template <class T>
std::optional<T> last(const std::vector<std::optional<T>> &values) {
  for (auto item = values.rbegin(); item != values.rend(); ++item) {
    if (*item) return **item;
  }
  return std::nullopt;
}

std::optional<Milliseconds> parseDurationString(std::string_view text) {
  // Effect-style duration input: "10 seconds", "1h30m", "250 millis".
  double total = 0;
  bool any = false;
  size_t index = 0;
  const auto skipSpace = [&] {
    while (index < text.size() && std::isspace(static_cast<unsigned char>(text[index])) != 0) index++;
  };
  skipSpace();
  while (index < text.size()) {
    const size_t numberStart = index;
    while (index < text.size() && (std::isdigit(static_cast<unsigned char>(text[index])) != 0 || text[index] == '.')) {
      index++;
    }
    if (index == numberStart) return std::nullopt;
    double number = 0;
    try {
      number = std::stod(std::string(text.substr(numberStart, index - numberStart)));
    } catch (...) {
      return std::nullopt;
    }
    skipSpace();
    const size_t unitStart = index;
    while (index < text.size() && std::isalpha(static_cast<unsigned char>(text[index])) != 0) index++;
    std::string unit(text.substr(unitStart, index - unitStart));
    std::transform(unit.begin(), unit.end(), unit.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    double factor = 0;
    if (unit == "ms" || unit == "milli" || unit == "millis" || unit == "millisecond" || unit == "milliseconds") {
      factor = 1;
    } else if (unit == "s" || unit == "sec" || unit == "secs" || unit == "second" || unit == "seconds") {
      factor = 1000;
    } else if (unit == "m" || unit == "min" || unit == "mins" || unit == "minute" || unit == "minutes") {
      factor = 60 * 1000;
    } else if (unit == "h" || unit == "hour" || unit == "hours") {
      factor = 60 * 60 * 1000;
    } else if (unit == "d" || unit == "day" || unit == "days") {
      factor = 24 * 60 * 60 * 1000;
    } else if (unit == "w" || unit == "week" || unit == "weeks") {
      factor = 7 * 24 * 60 * 60 * 1000;
    } else {
      return std::nullopt;
    }
    total += number * factor;
    any = true;
    skipSpace();
  }
  if (!any || !std::isfinite(total) || total < 0) return std::nullopt;
  return Milliseconds(static_cast<int64_t>(total));
}

// nullopt inner value means unbounded; nullopt outer value means invalid.
std::optional<std::optional<Milliseconds>> parseTimeoutValue(const std::optional<TimeoutValue> &value,
                                                            std::optional<Milliseconds> fallback) {
  using Parsed = std::optional<std::optional<Milliseconds>>;
  if (!value) return Parsed(fallback);
  return std::visit(
      [](const auto &item) -> Parsed {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, Milliseconds>) {
          if (item.count() < 0) return std::nullopt;
          return Parsed(item);
        } else if constexpr (std::is_same_v<T, bool>) {
          if (item) return std::nullopt;  // `true` is not a timeout
          return Parsed(std::nullopt);
        } else {
          const auto parsed = parseDurationString(item);
          if (!parsed) return std::nullopt;
          return Parsed(parsed);
        }
      },
      *value);
}

}  // namespace

std::optional<Json> mergeJsonRecords(const std::vector<std::optional<Json>> &items) { return mergeRecords(items); }

std::optional<NativeOptions> mergeNativeOptions(const std::vector<std::optional<NativeOptions>> &items) {
  return mergeRecords(items);
}

bool isValidHttpTimeout(const HttpTimeout &value) {
  if (const auto *number = std::get_if<double>(&value)) return std::isfinite(*number) && *number > 0;
  return !std::get<bool>(value);
}

std::string_view toString(RequestEncoding value) {
  switch (value) {
    case RequestEncoding::zstd: return "zstd";
    case RequestEncoding::gzip: return "gzip";
    case RequestEncoding::none: return "none";
  }
  return "none";
}

std::optional<RequestEncoding> requestEncodingFromString(std::string_view value) {
  if (value == "zstd") return RequestEncoding::zstd;
  if (value == "gzip") return RequestEncoding::gzip;
  if (value == "none") return RequestEncoding::none;
  return std::nullopt;
}

TimeoutConfig timeoutConfig(const std::optional<RequestTimeout> &timeout) {
  if (!timeout) return TimeoutConfig{};
  if (const auto *config = std::get_if<TimeoutConfig>(&*timeout)) return *config;
  const TimeoutValue value = std::visit(
      [](const auto &item) -> TimeoutValue {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, TimeoutConfig>) {
          return Milliseconds(0);  // unreachable: handled above
        } else {
          return item;
        }
      },
      *timeout);
  return TimeoutConfig{.total = value};
}

std::optional<Timeouts> parseTimeouts(const std::optional<RequestTimeout> &timeout) {
  if (!timeout) return DEFAULT_TIMEOUTS;
  const TimeoutConfig config = timeoutConfig(timeout);
  const auto total = parseTimeoutValue(config.total, std::nullopt);
  const auto headers = parseTimeoutValue(config.headers, Milliseconds(static_cast<int64_t>(DEFAULT_HTTP_TIMEOUT_MS)));
  const auto chunk = parseTimeoutValue(config.chunk, Milliseconds(static_cast<int64_t>(DEFAULT_CHUNK_TIMEOUT_MS)));
  if (!total || !headers || !chunk) return std::nullopt;
  Timeouts out;
  // A zero total has always meant no whole-request limit.
  out.total = *total;
  if (out.total && out.total->count() == 0) out.total = std::nullopt;
  out.headers = *headers;
  out.chunk = *chunk;
  return out;
}

std::optional<Milliseconds> decodeTimeout(const std::optional<RequestTimeout> &timeout,
                                          std::optional<Milliseconds> fallback) {
  if (!timeout) return fallback;
  if (const auto *duration = std::get_if<Milliseconds>(&*timeout)) {
    if (duration->count() < 0) throw std::runtime_error("Invalid timeout");
    return *duration;
  }
  if (const auto *disabled = std::get_if<bool>(&*timeout)) {
    if (*disabled) throw std::runtime_error("Invalid timeout");
    return std::nullopt;
  }
  if (const auto *text = std::get_if<std::string>(&*timeout)) {
    const auto parsed = parseDurationString(*text);
    if (!parsed) throw std::runtime_error("Invalid timeout: " + *text);
    return parsed;
  }
  throw std::runtime_error("Invalid timeout");
}

const Timeouts DEFAULT_TIMEOUTS{
    .total = std::nullopt,
    .headers = Milliseconds(static_cast<int64_t>(DEFAULT_HTTP_TIMEOUT_MS)),
    .chunk = Milliseconds(static_cast<int64_t>(DEFAULT_CHUNK_TIMEOUT_MS)),
};

MergedTransport mergeTransport(const std::vector<std::optional<HttpOptions>> &items) {
  std::vector<std::optional<TimeoutValue>> totals, headerValues, chunkValues;
  std::vector<std::optional<std::map<std::string, std::string>>> headers;
  std::vector<std::optional<std::map<std::string, std::string>>> query;
  std::vector<std::optional<Json>> bodies;
  std::vector<std::optional<RequestEncoding>> encodings;
  std::vector<std::optional<ClientTls>> tlsValues;
  for (const auto &item : items) {
    if (item) {
      const TimeoutConfig config = timeoutConfig(item->timeout);
      totals.push_back(config.total);
      headerValues.push_back(config.headers);
      chunkValues.push_back(config.chunk);
    } else {
      totals.push_back(std::nullopt);
      headerValues.push_back(std::nullopt);
      chunkValues.push_back(std::nullopt);
    }
    headers.push_back(item ? item->headers : std::nullopt);
    query.push_back(item ? item->query : std::nullopt);
    bodies.push_back(item ? item->body : std::nullopt);
    encodings.push_back(item ? item->encoding : std::nullopt);
    tlsValues.push_back(item ? item->tls : std::nullopt);
  }

  HttpOptions http;
  http.headers = mergeStringRecords(headers);
  TimeoutConfig timeout;
  timeout.total = last(totals);
  timeout.headers = last(headerValues);
  timeout.chunk = last(chunkValues);
  if (timeout.total || timeout.headers || timeout.chunk) http.timeout = timeout;
  http.query = mergeStringRecords(query);
  http.body = mergeRecords(bodies);
  http.encoding = last(encodings);
  http.tls = last(tlsValues);

  MergedTransport out;
  if (http.headers || http.timeout || http.query || http.body || http.encoding || http.tls) out.http = http;
  return out;
}

GenerationOptionsFields mergeGeneration(const std::vector<std::optional<GenerationOptionsFields>> &items) {
  std::vector<std::optional<double>> maxTokens, temperature, topP, topK, frequencyPenalty, presencePenalty, seed;
  std::vector<std::optional<std::vector<std::string>>> stop;
  for (const auto &item : items) {
    maxTokens.push_back(item ? item->maxTokens : std::nullopt);
    temperature.push_back(item ? item->temperature : std::nullopt);
    topP.push_back(item ? item->topP : std::nullopt);
    topK.push_back(item ? item->topK : std::nullopt);
    frequencyPenalty.push_back(item ? item->frequencyPenalty : std::nullopt);
    presencePenalty.push_back(item ? item->presencePenalty : std::nullopt);
    seed.push_back(item ? item->seed : std::nullopt);
    stop.push_back(item ? item->stop : std::nullopt);
  }
  GenerationOptionsFields out;
  out.maxTokens = last(maxTokens);
  out.temperature = last(temperature);
  out.topP = last(topP);
  out.topK = last(topK);
  out.frequencyPenalty = last(frequencyPenalty);
  out.presencePenalty = last(presencePenalty);
  out.seed = last(seed);
  out.stop = last(stop);
  return out;
}

std::optional<RequestOptions> mergeRequestOptions(const std::vector<std::optional<RequestOptions>> &items) {
  std::vector<std::optional<HttpOptions>> transport;
  std::vector<std::optional<NativeOptions>> native;
  for (const auto &item : items) {
    transport.push_back(item ? item->http : std::nullopt);
    native.push_back(item ? item->native : std::nullopt);
  }
  RequestOptions out;
  out.http = mergeTransport(transport).http;
  out.native = mergeNativeOptions(native);
  static_cast<GenerationOptionsFields &>(out) = mergeGeneration(
      std::vector<std::optional<GenerationOptionsFields>>(items.begin(), items.end()));
  if (!out.http && !out.native && !out.maxTokens && !out.temperature && !out.topP && !out.topK &&
      !out.frequencyPenalty && !out.presencePenalty && !out.seed && !out.stop) {
    return std::nullopt;
  }
  return out;
}

std::string_view toString(LanguageModelSanitizerCompatibility value) {
  switch (value) {
    case LanguageModelSanitizerCompatibility::gemini: return "gemini";
    case LanguageModelSanitizerCompatibility::moonshot: return "moonshot";
    case LanguageModelSanitizerCompatibility::none: return "none";
  }
  return "none";
}

std::optional<LanguageModelSanitizerCompatibility> sanitizerCompatibilityFromString(std::string_view value) {
  if (value == "gemini") return LanguageModelSanitizerCompatibility::gemini;
  if (value == "moonshot") return LanguageModelSanitizerCompatibility::moonshot;
  if (value == "none") return LanguageModelSanitizerCompatibility::none;
  return std::nullopt;
}

std::optional<Capabilities> mergeCapabilities(const std::vector<std::optional<Capabilities>> &layers) {
  std::vector<Capabilities> defined;
  for (const auto &layer : layers) {
    if (layer) defined.push_back(*layer);
  }
  if (defined.empty()) return std::nullopt;
  Capabilities merged;
  for (const auto &layer : defined) {
    if (layer.tools) {
      if (!merged.tools) {
        merged.tools = layer.tools;
      } else {
        Capabilities::Tools tools = *merged.tools;
        const Capabilities::Tools &next = *layer.tools;
        if (next.supported) tools.supported = next.supported;
        if (next.strict) tools.strict = next.strict;
        if (next.choice) tools.choice = next.choice;
        if (next.search) tools.search = next.search;
        if (next.freeform) tools.freeform = next.freeform;
        if (next.updates) tools.updates = next.updates;
        if (next.async) tools.async = next.async;
        merged.tools = tools;
      }
    }
    if (layer.reasoning) {
      if (!merged.reasoning) {
        merged.reasoning = layer.reasoning;
      } else {
        Capabilities::Reasoning reasoning = *merged.reasoning;
        const Capabilities::Reasoning &next = *layer.reasoning;
        if (next.supported) reasoning.supported = next.supported;
        if (next.default_) reasoning.default_ = next.default_;
        if (next.toggle) reasoning.toggle = next.toggle;
        if (next.effort) reasoning.effort = next.effort;
        if (next.budget) reasoning.budget = next.budget;
        if (next.updates) reasoning.updates = next.updates;
        if (next.blockBinding) reasoning.blockBinding = next.blockBinding;
        merged.reasoning = reasoning;
      }
    }
    if (layer.cache) merged.cache = layer.cache;
    if (layer.structuredOutput) merged.structuredOutput = layer.structuredOutput;
    if (layer.temperature) merged.temperature = layer.temperature;
    if (layer.topP) merged.topP = layer.topP;
    if (layer.topK) merged.topK = layer.topK;
    if (layer.systemUpdates) merged.systemUpdates = layer.systemUpdates;
    if (layer.store) merged.store = layer.store;
    if (layer.streamUsage) merged.streamUsage = layer.streamUsage;
    if (layer.serviceTier) merged.serviceTier = layer.serviceTier;
  }
  return merged;
}

bool isValidCacheTTL(std::string_view value) {
  size_t index = 0;
  while (index < value.size() && std::isdigit(static_cast<unsigned char>(value[index])) != 0) index++;
  if (index == 0) return false;
  const std::string_view unit = value.substr(index);
  return unit == "ms" || unit == "s" || unit == "m" || unit == "h" || unit == "d";
}

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

using lazycode::ai::schema::CacheHint;
using lazycode::ai::schema::CachePolicy;
using lazycode::ai::schema::CachePolicyObject;
using lazycode::ai::schema::CacheTTL;
using lazycode::ai::schema::GenerationOptionsFields;

GenerationOptionsFields Codec<GenerationOptionsFields>::decode(const Json &value) {
  ObjectDecoder fields(value);
  GenerationOptionsFields out;
  out.maxTokens = fields.optional<double>("maxTokens");
  out.temperature = fields.optional<double>("temperature");
  out.topP = fields.optional<double>("topP");
  out.topK = fields.optional<double>("topK");
  out.frequencyPenalty = fields.optional<double>("frequencyPenalty");
  out.presencePenalty = fields.optional<double>("presencePenalty");
  out.seed = fields.optional<double>("seed");
  out.stop = fields.optional<std::vector<std::string>>("stop");
  return out;
}

Json Codec<GenerationOptionsFields>::encode(const GenerationOptionsFields &value) {
  Json out = Json::object();
  put(out, "maxTokens", value.maxTokens);
  put(out, "temperature", value.temperature);
  put(out, "topP", value.topP);
  put(out, "topK", value.topK);
  put(out, "frequencyPenalty", value.frequencyPenalty);
  put(out, "presencePenalty", value.presencePenalty);
  put(out, "seed", value.seed);
  put(out, "stop", value.stop);
  return out;
}

CacheHint Codec<CacheHint>::decode(const Json &value) {
  ObjectDecoder fields(value);
  CacheHint out;
  out.type = fields.required<std::string>("type");
  if (out.type != "ephemeral" && out.type != "persistent") fields.fail("type", "expected ephemeral or persistent");
  const auto ttl = fields.optional<std::string>("ttl");
  if (ttl) {
    if (!lazycode::ai::schema::isValidCacheTTL(*ttl)) fields.fail("ttl", "expected a duration such as 5m or 1h");
    out.ttl = ttl;
  }
  return out;
}

Json Codec<CacheHint>::encode(const CacheHint &value) {
  Json out = Json::object();
  put(out, "type", value.type);
  put(out, "ttl", value.ttl);
  return out;
}

CachePolicyObject Codec<CachePolicyObject>::decode(const Json &value) {
  ObjectDecoder fields(value);
  CachePolicyObject out;
  out.tools = fields.optional<bool>("tools");
  out.system = fields.optional<bool>("system");
  if (fields.has("messages")) {
    const Json &messages = fields.value()["messages"];
    const bool valid = (messages.is_boolean() && messages.get<bool>() == false) ||
                       (messages.is_string() && (messages.get<std::string>() == "latest-user-message" ||
                                                 messages.get<std::string>() == "latest-assistant")) ||
                       (messages.is_object() && messages.contains("tail") && messages["tail"].is_number_integer() &&
                        messages["tail"].get<int64_t>() >= 0);
    if (!valid) fields.fail("messages", "expected false, a placement name or { tail }");
    out.messages = messages;
  }
  const auto ttl = fields.optional<std::string>("ttl");
  if (ttl) {
    if (!lazycode::ai::schema::isValidCacheTTL(*ttl)) fields.fail("ttl", "expected a duration such as 5m or 1h");
    out.ttl = ttl;
  }
  return out;
}

Json Codec<CachePolicyObject>::encode(const CachePolicyObject &value) {
  Json out = Json::object();
  put(out, "tools", value.tools);
  put(out, "system", value.system);
  put(out, "messages", value.messages);
  put(out, "ttl", value.ttl);
  return out;
}

CachePolicy Codec<CachePolicy>::decode(const Json &value) {
  if (value.is_string()) {
    const std::string text = value.get<std::string>();
    if (text != "auto" && text != "none") detail::mismatch("auto, none or a cache policy object", value);
    return text;
  }
  return decodeValue<CachePolicyObject>(value);
}

Json Codec<CachePolicy>::encode(const CachePolicy &value) {
  if (const auto *text = std::get_if<std::string>(&value)) return *text;
  return encodeValue(std::get<CachePolicyObject>(value));
}

}  // namespace lazycode::schema
