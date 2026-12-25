#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace lazycode::util::config_variable {

using EnvMap = std::map<std::string, std::optional<std::string>>;
using EnvLookup = std::function<std::optional<std::string>(const std::string &)>;

struct Warning {
  std::string message;
  std::string source;
  std::string reference;
  std::string path;
  std::optional<std::string> cause;

  bool operator==(const Warning &) const = default;
};

struct Options {
  // Returns nullopt when the file is missing or unreadable. Defaults to the
  // workspace filesystem helper, treating directories as unreadable.
  std::function<std::optional<std::string>(const std::string &)> readFileString;
  // Process environment fallback for env names not set in the input map.
  EnvLookup env;
  std::function<void(const Warning &)> warn;
  std::optional<std::string> home;
};

struct SubstituteInput {
  // type "path" when path is set, otherwise type "virtual" with source/dir.
  std::optional<std::string> path;
  std::optional<std::string> source;
  std::optional<std::string> dir;
  std::string text;
  std::optional<EnvMap> env;
  // Collects the resolved path of every {file:path} the text reads.
  std::set<std::string> *references = nullptr;
};

// Parses JSON/JSONC syntax (comments and trailing commas allowed) for
// substitution validation.
bool validJsonc(const std::string &text);

// Apply {env:VAR} substitutions to JSON/JSONC config text, escaping only when
// raw values break JSON.
std::string substituteEnv(const std::string &text, const std::optional<EnvMap> &env = std::nullopt,
                          const EnvLookup &processEnv = nullptr);

// Apply {env:VAR} and {file:path} substitutions to config text.
std::string substitute(const SubstituteInput &input, const Options &options = {});

}  // namespace lazycode::util::config_variable
