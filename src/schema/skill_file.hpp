#pragma once

#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::skill_file {

struct Parsed {
  static constexpr std::string_view tag = "Parsed";
  skill::Info skill;

  bool operator==(const Parsed &) const = default;
};

struct SkippedMarkdown {
  static constexpr std::string_view tag = "Skipped";
  static constexpr std::string_view reason = "markdown";

  bool operator==(const SkippedMarkdown &) const = default;
};

struct SkippedFrontmatter {
  static constexpr std::string_view tag = "Skipped";
  static constexpr std::string_view reason = "frontmatter";
  DecodeError issue;

  bool operator==(const SkippedFrontmatter &other) const {
    if (issue.issues.size() != other.issue.issues.size()) return false;
    for (size_t index = 0; index < issue.issues.size(); index++) {
      if (issue.issues[index].path != other.issue.issues[index].path ||
          issue.issues[index].message != other.issue.issues[index].message) {
        return false;
      }
    }
    return true;
  }
};

using ParseResult = std::variant<Parsed, SkippedMarkdown, SkippedFrontmatter>;

// Parses a skill markdown file's frontmatter and body into a skill definition.
ParseResult parse(const std::string &directory, const std::string &filepath, std::string_view content);

}  // namespace lazycode::schema::skill_file
