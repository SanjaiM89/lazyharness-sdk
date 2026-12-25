#include "ai/provider_claude_context_caps.hpp"

#include <algorithm>

namespace lazycode::ai::provider_plugin::claude_context_caps {

std::int64_t inputWindow(const schema::model::Info::Limit &limit) {
  const std::int64_t input = limit.input.value_or(0);
  const std::int64_t context = limit.context;
  if (input != 0 && context != 0) return std::min(input, context);
  return input != 0 ? input : context;
}

void applyPlugin(Catalog &catalog) {
  for (auto &[providerID, models] : catalog.providers) {
    (void)providerID;
    for (auto &[modelID, model] : models) {
      (void)modelID;
      if (!model.family || !model.family->starts_with("claude")) continue;
      if (inputWindow(model.limit) <= contextCap) continue;
      model.limit.context = contextCap;
    }
  }
}

}  // namespace lazycode::ai::provider_plugin::claude_context_caps
