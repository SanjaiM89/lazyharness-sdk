#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lazycode::util {

struct GoModelRef {
  std::string providerID;
  std::string modelID;
  std::optional<std::string> status;
};

// Go models Console serves only where Global regions are allowed; inference
// refuses them in a default workspace.
bool needsGlobalRegion(const std::string &modelID);

// The first Go model a workspace with default privacy regions can use, in
// catalog order: not deprecated and not Global-region only.
template <class T, class Ref>
std::optional<T> firstAllowedGoModel(const std::vector<T> &models, Ref ref) {
  for (const auto &model : models) {
    const GoModelRef value = ref(model);
    if (value.providerID == "opencode-go" && value.status != "deprecated" && !needsGlobalRegion(value.modelID)) {
      return model;
    }
  }
  return std::nullopt;
}

}  // namespace lazycode::util
