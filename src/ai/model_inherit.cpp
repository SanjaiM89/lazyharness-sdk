#include "ai/model_inherit.hpp"

#include <array>
#include <string_view>

#include "ai/provider_package_metadata.hpp"

namespace lazycode::ai::model_inherit {
namespace {

namespace Metadata = provider_package_metadata;

const std::array<std::string_view, 10> bedrockSettings = {
    "profile",    "credentials", "auth",       "accessKeyId", "secretAccessKey",
    "sessionToken", "credentialProvider", "bearerToken", "endpoint", "region",
};

bool bedrockKey(std::string_view key) {
  for (const auto item : bedrockSettings) {
    if (item == key) return true;
  }
  return false;
}

}  // namespace

const std::map<std::string, std::string> &transcriptionEntrypoints() {
  static const std::map<std::string, std::string> entries = {
      {"@opencode/ai/protocols/openai-transcription",
       "@opencode/ai/providers/openai-compatible/transcriptions"},
  };
  return entries;
}

std::optional<schema::provider::Settings> inheritedSettings(
    const std::optional<schema::provider::Info> &provider,
    const std::optional<std::string> &specifier) {
  if (!provider || !provider->settings) return std::nullopt;
  const std::string identity = provider->canonical.value_or(provider->id);
  const auto packageProvider = Metadata::get(Metadata::packageName(provider->package));
  if (identity != schema::provider::ids::amazonBedrock &&
      (!packageProvider || packageProvider->provider != schema::provider::ids::amazonBedrock)) {
    return provider->settings;
  }

  const std::string rawName = specifier ? *specifier : provider->package;
  const std::string name = Metadata::packageName(rawName);
  const auto entrypoint = transcriptionEntrypoints().find(name);
  const std::string mapped = entrypoint == transcriptionEntrypoints().end() ? name : entrypoint->second;
  const auto target = Metadata::get(mapped);
  if (!target || target->provider == schema::provider::ids::amazonBedrock) return provider->settings;

  // Custom packages own their settings. Alibaba also reads region to select its
  // endpoint, so it keeps that key while dropping the rest of the AWS settings.
  const bool keepRegion = target->provider == "alibaba";
  schema::provider::Settings out = *provider->settings;
  for (auto it = out.rest.begin(); it != out.rest.end();) {
    if ((!keepRegion && bedrockKey(it->first)) || (keepRegion && it->first != "region" && bedrockKey(it->first))) {
      it = out.rest.erase(it);
    } else {
      ++it;
    }
  }
  return out;
}

}  // namespace lazycode::ai::model_inherit
