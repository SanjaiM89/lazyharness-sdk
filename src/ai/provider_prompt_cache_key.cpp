#include "ai/provider_prompt_cache_key.hpp"

namespace lazycode::ai::provider_plugin::prompt_cache_key {

const std::vector<std::string> &providerIDs() {
  static const std::vector<std::string> ids = {
      "abliteration-ai", "aihubmix",    "anyapi",          "auriko",
      "edenai",          "jalapeno",    "llama",           "morph",
      "snowflake-cortex", "tencent-tokenhub", "upstage",    "venice",
  };
  return ids;
}

void apply(lazycode::schema::provider::Info &provider) {
  if (!provider.compatibility) provider.compatibility.emplace();
  provider.compatibility->supportsPromptCacheKey = true;
}

void applyPlugin(std::map<std::string, lazycode::schema::provider::Info> &providers) {
  for (const auto &id : providerIDs()) {
    const auto found = providers.find(id);
    if (found == providers.end()) continue;
    apply(found->second);
  }
}

}  // namespace lazycode::ai::provider_plugin::prompt_cache_key
