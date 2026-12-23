#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::ai::protocols::utils::claude_model {

inline constexpr std::string_view THINKING_BINDING_BETA = "thinking-binding-controls-2026-08-01";
inline constexpr std::string_view THINKING_TITLES_BETA = "thinking-display-titles-2026-12-01";

struct Version {
  std::string family;
  int major = 0;
  int minor = 0;

  bool operator==(const Version &) const = default;
};

// Accept gateway namespaces and Vertex suffixes without treating a snapshot
// date as a minor version.
std::optional<Version> claudeVersion(const std::string &id);

bool claudeAtLeast(const std::string &id, int major, int minor = 0);

// The model's declared capability wins over the version heuristic. Generic
// over the model type, which the port has not fixed yet.
template <class Model>
bool supportsThinkingBlockBinding(const Model &model) {
  if (model.capabilities && model.capabilities->reasoning && model.capabilities->reasoning->blockBinding) {
    return *model.capabilities->reasoning->blockBinding;
  }
  return claudeAtLeast(model.id, 5, 1);
}

}  // namespace lazycode::ai::protocols::utils::claude_model
