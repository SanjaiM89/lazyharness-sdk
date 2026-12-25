#include "ai/claude_agent/claude/probe.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace lazycode::ai::claude_agent::claude::probe {

namespace {

// Mirrors Number(part) from the upstream parser: an empty part is zero and
// anything that is not a finite decimal number is NaN.
double parsePart(const std::string &part) {
  if (part.empty()) return 0.0;
  char *end = nullptr;
  const double value = std::strtod(part.c_str(), &end);
  if (end == part.c_str() || *end != '\0') return std::numeric_limits<double>::quiet_NaN();
  return value;
}

std::vector<double> parseVersion(const std::string &value) {
  const size_t suffix = value.find_first_of("-+");
  const std::string release = suffix == std::string::npos ? value : value.substr(0, suffix);
  std::vector<double> parts;
  size_t start = 0;
  while (true) {
    const size_t dot = release.find('.', start);
    parts.push_back(parsePart(dot == std::string::npos ? release.substr(start) : release.substr(start, dot - start)));
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  return parts;
}

bool safeInteger(double value) {
  // Number.isSafeInteger: finite integral value within +/-(2^53 - 1).
  constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;
  return std::isfinite(value) && std::trunc(value) == value && std::fabs(value) <= MAX_SAFE_INTEGER;
}

}  // namespace

bool atLeast(const std::string &version, const std::string &minimum) {
  const std::vector<double> current = parseVersion(version);
  const std::vector<double> required = parseVersion(minimum);
  for (size_t index = 0; index < required.size(); ++index) {
    const double have = index < current.size() ? current[index] : 0.0;
    if (have != required[index]) return have > required[index];
  }
  return true;
}

std::optional<std::string> versionError(const std::optional<std::string> &version) {
  const bool reported = version.has_value() && !version->empty();
  if (reported && atLeast(*version, MINIMUM_VERSION)) return std::nullopt;
  const std::string message = reported ? "Claude Code " + *version + " is too old; " + MINIMUM_VERSION +
                                            " or later is required."
                                        : "Claude Code did not report its version, so compatibility could not be checked.";
  return message + " Run `claude update`.";
}

bool supportsContext(const std::optional<std::string> &version) {
  return version.has_value() && !version->empty() && atLeast(*version, CONTEXT_DISCOVERY_VERSION);
}

std::int64_t contextWindow(const schema::Json &usage) {
  if (usage.is_object()) {
    const auto found = usage.find("rawMaxTokens");
    if (found != usage.end() && found->is_number()) {
      const double value = found->get<double>();
      if (safeInteger(value) && value > 0) return static_cast<std::int64_t>(value);
    }
  }
  throw std::runtime_error("Claude Code did not report a valid context window");
}

bool isLoggedIn(const AccountInfo &account) {
  return account.tokenSource != std::optional<std::string>("none") || account.apiKeySource.has_value();
}

std::string loginMessage(const std::optional<std::string> &configDir, bool windows) {
  if (!configDir || configDir->empty())
    return "Claude Code is not logged in. Run `claude auth login` in a terminal.";
  if (windows)
    return "Claude Code is not logged in. Run `$env:CLAUDE_CONFIG_DIR = \"" + *configDir +
           "\"; claude auth login` in PowerShell.";
  return "Claude Code is not logged in. Run `CLAUDE_CONFIG_DIR=\"" + *configDir +
         "\" claude auth login` in a terminal.";
}

}  // namespace lazycode::ai::claude_agent::claude::probe
