#include "util/config_variable.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <regex>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "util/fs_util.hpp"

namespace lazycode::util::config_variable {

namespace {

using Json = nlohmann::json;

class JsoncValidator {
 public:
  explicit JsoncValidator(const std::string &text) : text_(text) {}

  bool valid() {
    skip();
    if (!ok_ || !value()) return false;
    skip();
    return ok_ && pos_ == text_.size();
  }

 private:
  const std::string &text_;
  size_t pos_ = 0;
  bool ok_ = true;

  bool startsWith(const char *literal) const {
    const size_t length = std::char_traits<char>::length(literal);
    return pos_ + length <= text_.size() && text_.compare(pos_, length, literal) == 0;
  }

  void skip() {
    while (pos_ < text_.size() && ok_) {
      const char c = text_[pos_];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos_;
        continue;
      }
      if (c == '/' && pos_ + 1 < text_.size()) {
        if (text_[pos_ + 1] == '/') {
          pos_ += 2;
          while (pos_ < text_.size() && text_[pos_] != '\n') ++pos_;
          continue;
        }
        if (text_[pos_ + 1] == '*') {
          const size_t end = text_.find("*/", pos_ + 2);
          if (end == std::string::npos) {
            ok_ = false;
            return;
          }
          pos_ = end + 2;
          continue;
        }
      }
      break;
    }
  }

  bool value() {
    if (pos_ >= text_.size()) return false;
    const char c = text_[pos_];
    if (c == '{') return object();
    if (c == '[') return array();
    if (c == '"') return string();
    if (c == '-' || (c >= '0' && c <= '9')) return number();
    if (startsWith("true")) {
      pos_ += 4;
      return true;
    }
    if (startsWith("false")) {
      pos_ += 5;
      return true;
    }
    if (startsWith("null")) {
      pos_ += 4;
      return true;
    }
    return false;
  }

  bool object() {
    ++pos_;
    skip();
    if (!ok_) return false;
    if (pos_ < text_.size() && text_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (true) {
      skip();
      if (!ok_ || !string()) return false;
      skip();
      if (!ok_ || pos_ >= text_.size() || text_[pos_] != ':') return false;
      ++pos_;
      skip();
      if (!ok_ || !value()) return false;
      skip();
      if (!ok_ || pos_ >= text_.size()) return false;
      if (text_[pos_] == '}') {
        ++pos_;
        return true;
      }
      if (text_[pos_] != ',') return false;
      ++pos_;
      skip();
      if (!ok_) return false;
      // Trailing comma.
      if (pos_ < text_.size() && text_[pos_] == '}') {
        ++pos_;
        return true;
      }
    }
  }

  bool array() {
    ++pos_;
    skip();
    if (!ok_) return false;
    if (pos_ < text_.size() && text_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (true) {
      skip();
      if (!ok_ || !value()) return false;
      skip();
      if (!ok_ || pos_ >= text_.size()) return false;
      if (text_[pos_] == ']') {
        ++pos_;
        return true;
      }
      if (text_[pos_] != ',') return false;
      ++pos_;
      skip();
      if (!ok_) return false;
      // Trailing comma.
      if (pos_ < text_.size() && text_[pos_] == ']') {
        ++pos_;
        return true;
      }
    }
  }

  bool string() {
    if (pos_ >= text_.size() || text_[pos_] != '"') return false;
    ++pos_;
    while (pos_ < text_.size()) {
      const unsigned char c = static_cast<unsigned char>(text_[pos_]);
      if (c == '"') {
        ++pos_;
        return true;
      }
      if (c == '\\') {
        ++pos_;
        if (pos_ >= text_.size()) return false;
        const char escaped = text_[pos_];
        if (escaped == '"' || escaped == '\\' || escaped == '/' || escaped == 'b' || escaped == 'f' ||
            escaped == 'n' || escaped == 'r' || escaped == 't') {
          ++pos_;
        } else if (escaped == 'u') {
          ++pos_;
          for (int i = 0; i < 4; ++i) {
            if (pos_ >= text_.size() || !std::isxdigit(static_cast<unsigned char>(text_[pos_]))) return false;
            ++pos_;
          }
        } else {
          return false;
        }
        continue;
      }
      if (c < 0x20) return false;
      ++pos_;
    }
    return false;
  }

  bool number() {
    if (pos_ < text_.size() && text_[pos_] == '-') ++pos_;
    if (pos_ >= text_.size()) return false;
    if (text_[pos_] == '0') {
      ++pos_;
    } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    } else {
      return false;
    }
    if (pos_ < text_.size() && text_[pos_] == '.') {
      ++pos_;
      if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') return false;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    }
    if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
      ++pos_;
      if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
      if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') return false;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
    }
    return true;
  }
};

std::optional<std::string> processEnvironment(const std::string &name) {
  const char *value = std::getenv(name.c_str());
  if (value == nullptr) return std::nullopt;
  return std::string(value);
}

std::string escapeJsonString(const std::string &value) {
  const std::string quoted = Json(value).dump();
  return quoted.substr(1, quoted.size() - 2);
}

std::string replaceEnv(const std::string &text, const std::optional<EnvMap> &env, const EnvLookup &processEnv,
                       bool escape) {
  if (text.find("{env:") == std::string::npos) return text;
  static const std::regex pattern(R"(\{env:([^}]+)\})");
  const auto lookup = processEnv ? processEnv : EnvLookup(processEnvironment);
  std::string out;
  size_t cursor = 0;
  for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
    const std::smatch &match = *it;
    const size_t index = static_cast<size_t>(match.position());
    out += text.substr(cursor, index - cursor);
    const std::string name = match[1].str();
    std::optional<std::string> value;
    if (env) {
      const auto found = env->find(name);
      if (found != env->end() && found->second) value = found->second;
    }
    if (!value) value = lookup(name);
    const std::string resolved = value.value_or("");
    out += escape ? escapeJsonString(resolved) : resolved;
    cursor = index + static_cast<size_t>(match.length());
  }
  out += text.substr(cursor);
  return out;
}

std::string trim(const std::string &value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) ++start;
  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
  return value.substr(start, end - start);
}

std::string trimStart(const std::string &value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) ++start;
  return value.substr(start);
}

std::string homeDirectory(const std::optional<std::string> &home) {
  if (home) return *home;
  const char *value = std::getenv("HOME");
  return value == nullptr ? std::string() : std::string(value);
}

std::string resolvePath(const std::string &base, const std::string &path) {
  const std::filesystem::path target(path);
  std::filesystem::path resolved;
  if (target.is_absolute()) {
    resolved = target;
  } else {
    std::filesystem::path root(base);
    if (root.is_relative()) root = std::filesystem::current_path() / root;
    resolved = root / target;
  }
  std::string result = resolved.lexically_normal().string();
  // Node's path.resolve keeps only the root trailing slash.
  while (result.size() > 1 && result.back() == '/') result.pop_back();
  return result;
}

std::optional<std::string> defaultReadFile(const std::string &path) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(path, error) || error) return std::nullopt;
  try {
    return fs_util::readFileStringSafe(path);
  } catch (const std::exception &) {
    return std::nullopt;
  }
}

std::string substituteFiles(const SubstituteInput &input, const std::string &text, const Options &options) {
  const bool fromPath = input.path.has_value();
  const std::string configSource = fromPath ? *input.path : input.source.value_or("");
  std::string configDir;
  if (fromPath) {
    configDir = std::filesystem::path(*input.path).parent_path().string();
    if (configDir.empty()) configDir = ".";
  } else {
    configDir = input.dir.value_or("");
  }
  static const std::regex pattern(R"(\{file:[^}]+\})");
  std::string out;
  size_t cursor = 0;
  for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
    const std::smatch &match = *it;
    const size_t index = static_cast<size_t>(match.position());
    const std::string token = match.str();
    out += text.substr(cursor, index - cursor);

    const size_t newline = index == 0 ? std::string::npos : text.rfind('\n', index - 1);
    const size_t lineStart = newline == std::string::npos ? 0 : newline + 1;
    const std::string prefix = trimStart(text.substr(lineStart, index - lineStart));
    if (prefix.starts_with("//")) {
      out += token;
      cursor = index + token.size();
      continue;
    }

    const std::string filePath = token.substr(6, token.size() - 7);
    std::string expandedPath = filePath;
    if (filePath.starts_with("~/")) {
      expandedPath = (std::filesystem::path(homeDirectory(options.home)) / filePath.substr(2)).string();
    }
    const std::string resolvedPath = resolvePath(configDir, expandedPath);
    if (input.references != nullptr) input.references->insert(resolvedPath);

    std::string content;
    std::optional<std::string> cause;
    try {
      const auto reader = options.readFileString ? options.readFileString : defaultReadFile;
      const auto value = reader(resolvedPath);
      if (value) {
        content = *value;
      } else {
        cause = "file is missing or unreadable";
      }
    } catch (const std::exception &error) {
      cause = std::string(error.what());
    }
    if (cause) {
      if (options.warn) {
        options.warn(Warning{"config file reference is missing or unreadable", configSource, token, resolvedPath,
                             cause});
      }
      content.clear();
    }
    out += escapeJsonString(trim(content));
    cursor = index + token.size();
  }
  out += text.substr(cursor);
  return out;
}

}  // namespace

bool validJsonc(const std::string &text) { return JsoncValidator(text).valid(); }

std::string substituteEnv(const std::string &text, const std::optional<EnvMap> &env, const EnvLookup &processEnv) {
  if (text.find("{env:") == std::string::npos) return text;
  const std::string raw = replaceEnv(text, env, processEnv, false);
  if (validJsonc(raw)) return raw;
  return replaceEnv(text, env, processEnv, true);
}

std::string substitute(const SubstituteInput &input, const Options &options) {
  const auto lookup = [&](const std::string &name) -> std::optional<std::string> {
    const auto envFn = options.env ? options.env : EnvLookup(processEnvironment);
    if (input.env) {
      const auto found = input.env->find(name);
      if (found != input.env->end() && found->second) return found->second;
    }
    return envFn(name);
  };
  if (input.text.find("{file:") == std::string::npos) {
    if (input.text.find("{env:") == std::string::npos) return input.text;
    const std::string raw = replaceEnv(input.text, input.env, lookup, false);
    if (validJsonc(raw)) return raw;
    return replaceEnv(input.text, input.env, lookup, true);
  }
  // Escape only when raw values break the JSON (e.g. Windows paths), so configs
  // that parse today keep their meaning.
  const std::string raw = substituteFiles(input, replaceEnv(input.text, input.env, lookup, false), options);
  if (input.text.find("{env:") == std::string::npos) return raw;
  if (validJsonc(raw)) return raw;
  return substituteFiles(input, replaceEnv(input.text, input.env, lookup, true), options);
}

}  // namespace lazycode::util::config_variable
