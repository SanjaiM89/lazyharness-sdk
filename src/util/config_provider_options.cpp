#include "util/config_provider_options.hpp"

#include <array>
#include <string_view>

#include "util/record.hpp"

namespace lazycode::util::config_provider_options {

namespace {

bool isCompatibleKey(std::string_view key) {
  static constexpr std::array<std::string_view, 13> keys = {
      "apiKey",         "baseURL",         "headers",       "body",       "extraBody",
      "timeout",        "chunkTimeout",    "headerTimeout", "disabled",   "reasoningEffort",
      "textVerbosity",  "user",            "strictJsonSchema",
  };
  for (const auto candidate : keys) {
    if (candidate == key) return true;
  }
  return false;
}

}  // namespace

ProviderResult provider(const Json &options) {
  ProviderResult out;
  if (!lazycode::util::isRecord(options)) return out;
  for (const auto &[key, value] : options.items()) {
    if (key == "headers" || key == "body") continue;
    out.settings[key] = value;
  }
  if (options.contains("headers") && lazycode::util::isRecord(options.at("headers"))) {
    Json headers = Json::object();
    for (const auto &[key, value] : options.at("headers").items()) {
      if (value.is_string()) headers[key] = value;
    }
    out.headers = headers;
  }
  if (options.contains("body") && lazycode::util::isRecord(options.at("body"))) {
    out.body = options.at("body");
  }
  return out;
}

Json model(const Json &options) { return options; }

CompatibleModelResult compatibleModel(const Json &options) {
  CompatibleModelResult out;
  if (!lazycode::util::isRecord(options)) return out;
  Json body = Json::object();
  bool hasBody = false;
  for (const auto &[key, value] : options.items()) {
    if (isCompatibleKey(key)) {
      out.settings[key] = value;
    } else {
      body[key] = value;
      hasBody = true;
    }
  }
  if (hasBody) out.body = std::move(body);
  return out;
}

}  // namespace lazycode::util::config_provider_options
