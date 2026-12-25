#include "schema/skill_file.hpp"

#include <algorithm>
#include <cctype>
#include <optional>

#include "util/config_markdown.hpp"

namespace lazycode::schema::skill_file {
namespace {

std::string asciiLower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

std::string trim(std::string_view value) {
  const auto isSpace = [](unsigned char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
  };
  size_t start = 0;
  size_t end = value.size();
  while (start < end && isSpace(static_cast<unsigned char>(value[start]))) ++start;
  while (end > start && isSpace(static_cast<unsigned char>(value[end - 1]))) --end;
  return std::string(value.substr(start, end - start));
}

std::optional<bool> booleanValue(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  if (value.is_number()) {
    const double number = value.get<double>();
    if (number == 1) return true;
    if (number == 0) return false;
    return std::nullopt;
  }
  if (!value.is_string()) return std::nullopt;
  const std::string normalized = asciiLower(trim(value.get<std::string>()));
  if (normalized == "true" || normalized == "yes" || normalized == "on" || normalized == "1") return true;
  if (normalized == "false" || normalized == "no" || normalized == "off" || normalized == "0") return false;
  return std::nullopt;
}

std::optional<bool> metadataBoolean(const Json &metadata, const std::string &key) {
  if (!metadata.is_object()) return std::nullopt;
  const auto found = metadata.find(key);
  if (found == metadata.end()) return std::nullopt;
  return booleanValue(*found);
}

std::string nodeDirname(const std::string &input) {
  if (input.empty()) return ".";
  size_t end = input.size();
  while (end > 1 && input[end - 1] == '/') --end;
  if (end == 1 && input[0] == '/') return "/";
  const size_t slash = input.rfind('/', end - 1);
  if (slash == std::string::npos) return ".";
  if (slash == 0) return "/";
  size_t trimmed = slash;
  while (trimmed > 1 && input[trimmed - 1] == '/') --trimmed;
  return input.substr(0, trimmed);
}

std::string nodeBasename(const std::string &input, const std::string &suffix = {}) {
  if (input.empty()) return {};
  size_t end = input.size();
  while (end > 1 && input[end - 1] == '/') --end;
  if (end == 1 && input[0] == '/') return {};
  const size_t slash = input.rfind('/', end - 1);
  std::string base = input.substr(slash == std::string::npos ? 0 : slash + 1, end - (slash == std::string::npos ? 0 : slash + 1));
  if (!suffix.empty() && base.size() > suffix.size() && base.compare(base.size() - suffix.size(), suffix.size(), suffix) == 0) {
    base.erase(base.size() - suffix.size());
  }
  return base;
}

}  // namespace

ParseResult parse(const std::string &directory, const std::string &filepath, std::string_view content) {
  const auto markdown = util::config_markdown::parseOption(content);
  if (!markdown) return SkippedMarkdown{};

  const Json &data = markdown->data;
  if (!data.is_object()) {
    return SkippedFrontmatter{DecodeError{{Issue{"", "expected an object"}}}};
  }

  std::vector<Issue> issues;
  std::optional<std::string> name;
  if (const auto found = data.find("name"); found != data.end()) {
    if (!found->is_string()) {
      issues.push_back(Issue{"name", "expected string"});
    } else {
      name = found->get<std::string>();
    }
  }
  std::optional<std::string> description;
  if (const auto found = data.find("description"); found != data.end()) {
    if (!found->is_string()) {
      issues.push_back(Issue{"description", "expected string"});
    } else {
      description = found->get<std::string>();
    }
  }
  if (!issues.empty()) return SkippedFrontmatter{DecodeError{std::move(issues)}};

  const std::string base = nodeBasename(filepath);
  const std::string id =
      nodeDirname(filepath) == directory && base != "SKILL.md" ? nodeBasename(filepath, ".md")
                                                               : nodeBasename(nodeDirname(filepath));

  std::optional<bool> opencodeAutoinvoke;
  if (const auto metadata = data.find("metadata"); metadata != data.end()) {
    opencodeAutoinvoke = metadataBoolean(*metadata, "opencode/autoinvoke");
  }
  std::optional<bool> disableModelInvocation;
  if (const auto found = data.find("disable-model-invocation"); found != data.end()) {
    disableModelInvocation = booleanValue(*found);
  }
  const std::optional<bool> autoinvoke =
      opencodeAutoinvoke ? opencodeAutoinvoke
                         : (disableModelInvocation && *disableModelInvocation ? std::optional<bool>(false)
                                                                             : std::nullopt);

  skill::Info skill;
  skill.id = id;
  skill.name = name ? *name : id;
  skill.description = description;
  skill.autoinvoke = autoinvoke;
  skill.path = filepath;
  skill.content = markdown->content;
  return Parsed{std::move(skill)};
}

}  // namespace lazycode::schema::skill_file
