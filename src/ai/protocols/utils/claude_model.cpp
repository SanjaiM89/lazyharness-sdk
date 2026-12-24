#include "ai/protocols/utils/claude_model.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace lazycode::ai::protocols::utils::claude_model {

std::optional<Version> claudeVersion(const std::string &id) {
  std::string lower = id;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  // Upstream's named groups, as numbered ones: std::regex has no named captures.
  static const std::regex pattern(R"((?:^|/|\.)claude-([a-z]+)-([0-9]+)(?:(?:\.|-)([0-9]{1,2}))?(?:$|[-:@]))");
  std::smatch match;
  if (!std::regex_search(lower, match, pattern)) return std::nullopt;
  return Version{match[1].str(), std::stoi(match[2].str()), match[3].matched ? std::stoi(match[3].str()) : 0};
}

bool claudeAtLeast(const std::string &id, int major, int minor) {
  const auto version = claudeVersion(id);
  return version && (version->major > major || (version->major == major && version->minor >= minor));
}

}  // namespace lazycode::ai::protocols::utils::claude_model
