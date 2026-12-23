#include "util/npm_config.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

extern char **environ;

namespace lazycode::util::npm_config {
namespace {

namespace fs = std::filesystem;

using Json = schema::Json;

// The value shapes npm's definitions assign to the keys this project reads.
// Unknown keys stay strings apart from the generic true/false conversion.
enum class Kind { string, boolean, number, list };

Kind kindOf(std::string_view key) {
  if (key == "ignore-scripts" || key == "audit" || key == "fund" || key == "save-dev" ||
      key == "save-peer" || key == "package-lock") {
    return Kind::boolean;
  }
  if (key == "omit" || key == "include" || key == "workspace") return Kind::list;
  if (key == "fetch-retries" || key == "fetch-retry-mintimeout" || key == "fetch-retry-maxtimeout" ||
      key == "fetch-timeout" || key == "maxsockets") {
    return Kind::number;
  }
  return Kind::string;
}

std::string trim(std::string_view text) {
  const size_t begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string_view::npos) return {};
  const size_t end = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(begin, end - begin + 1));
}

std::string unquote(std::string value) {
  if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

// npm expands ${NAME} in .npmrc values from the environment.
std::string expandEnvironment(std::string value) {
  size_t start = 0;
  while ((start = value.find("${", start)) != std::string::npos) {
    const size_t end = value.find('}', start + 2);
    if (end == std::string::npos) break;
    const std::string name = value.substr(start + 2, end - start - 2);
    const char *replacement = std::getenv(name.c_str());
    value.replace(start, end - start + 1, replacement ? replacement : "");
    start += replacement ? std::string_view(replacement).size() : 0;
  }
  return value;
}

// `ignore-scripts` becomes `ignoreScripts`; scoped and path-like keys
// (`@acme:registry`, `//host/:_authToken`) are already canonical.
std::string normalizeKey(const std::string &key) {
  if (!key.empty() && (key.front() == '@' || key.find(':') != std::string::npos ||
                       key.find('/') != std::string::npos)) {
    return key;
  }
  std::string out;
  bool uppercaseNext = false;
  for (const char character : key) {
    if (character == '-' || character == '_') {
      uppercaseNext = true;
      continue;
    }
    out += uppercaseNext ? static_cast<char>(std::toupper(static_cast<unsigned char>(character))) : character;
    uppercaseNext = false;
  }
  return out;
}

Json convert(const std::string &value, Kind kind, bool listItem) {
  switch (kind) {
    case Kind::boolean:
      if (value == "true") return true;
      if (value == "false") return false;
      return value;
    case Kind::number: {
      try {
        size_t consumed = 0;
        const long long number = std::stoll(value, &consumed);
        if (consumed == value.size()) return number;
      } catch (const std::exception &) {
      }
      return value;
    }
    case Kind::list:
      return listItem ? Json(value) : Json::array({value});
    case Kind::string:
      break;
  }
  if (value == "true") return true;
  if (value == "false") return false;
  return value;
}

// Parses one ini file and applies it over `config`, replacing whole keys.
void applyFile(Json &config, const fs::path &file) {
  std::ifstream input(file);
  if (!input) return;
  Json parsed = Json::object();
  std::string line;
  while (std::getline(input, line)) {
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') continue;
    const size_t equals = trimmed.find('=');
    std::string key = equals == std::string::npos ? trimmed : trim(trimmed.substr(0, equals));
    std::string value = equals == std::string::npos ? "true" : trim(trimmed.substr(equals + 1));
    const bool list = key.size() >= 2 && key.compare(key.size() - 2, 2, "[]") == 0;
    if (list) key.resize(key.size() - 2);
    value = expandEnvironment(unquote(value));
    const std::string normalized = normalizeKey(key);
    const Kind kind = kindOf(key);
    if (list || kind == Kind::list) {
      Json &target = parsed[normalized];
      if (!target.is_array()) target = Json::array();
      target.push_back(convert(value, kind, true));
    } else {
      parsed[normalized] = convert(value, kind, false);
    }
  }
  for (auto &[key, value] : parsed.items()) config[key] = std::move(value);
}

void applyEnvironment(Json &config) {
  constexpr std::string_view prefix = "npm_config_";
  for (char **entry = environ; *entry != nullptr; ++entry) {
    const std::string_view variable(*entry);
    if (variable.size() <= prefix.size()) continue;
    std::string name(variable.substr(0, prefix.size()));
    for (char &character : name) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    if (name != prefix) continue;
    const size_t equals = variable.find('=');
    if (equals == std::string_view::npos) continue;
    std::string key(variable.substr(prefix.size(), equals - prefix.size()));
    for (char &character : key) {
      if (character == '_') character = '-';
    }
    const std::string value(variable.substr(equals + 1));
    const std::string normalized = normalizeKey(key);
    if (kindOf(key) == Kind::list) {
      config[normalized] = Json::array({value});
    } else {
      config[normalized] = convert(value, kindOf(key), false);
    }
  }
}

}  // namespace

Json load(const std::string &dir) {
  Json config = Json::object();
  config["registry"] = "https://registry.npmjs.org";

  const fs::path root(dir);
  applyFile(config, root / "etc" / "npmrc");
  if (const char *home = std::getenv("HOME")) applyFile(config, fs::path(home) / ".npmrc");
  applyFile(config, root / ".npmrc");
  applyEnvironment(config);
  return config;
}

std::string registry(const std::string &dir) {
  const Json config = load(dir);
  std::string registry = "https://registry.npmjs.org";
  if (config.contains("registry") && config["registry"].is_string()) {
    registry = config["registry"].get<std::string>();
  }
  return registry.ends_with('/') ? registry.substr(0, registry.size() - 1) : registry;
}

}  // namespace lazycode::util::npm_config
