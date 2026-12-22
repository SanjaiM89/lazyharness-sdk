#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/prompt.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::prompt_input {

struct FileAttachment {
  // A file: URL on the server, a data: URL, or a media: ref from a message.
  std::string uri;
  // Source metadata does not require reopening the original file.
  std::optional<prompt::FileSource> source;
  std::optional<std::string> name;
  std::optional<std::string> description;
  std::optional<prompt::PromptMention> mention;

  bool operator==(const FileAttachment &) const = default;
};

struct SkillAttachment {
  skill::ID id;
  std::optional<prompt::PromptMention> mention;

  bool operator==(const SkillAttachment &) const = default;
};

struct Prompt {
  std::string text;
  std::optional<std::vector<FileAttachment>> files;
  std::optional<std::vector<prompt::AgentAttachment>> agents;
  std::optional<std::vector<SkillAttachment>> skills;

  bool operator==(const Prompt &) const = default;
};

}  // namespace lazycode::schema::prompt_input

namespace lazycode::schema {

template <>
struct Codec<prompt_input::FileAttachment> {
  static prompt_input::FileAttachment decode(const Json &value);
  static Json encode(const prompt_input::FileAttachment &value);
};

template <>
struct Codec<prompt_input::SkillAttachment> {
  static prompt_input::SkillAttachment decode(const Json &value);
  static Json encode(const prompt_input::SkillAttachment &value);
};

template <>
struct Codec<prompt_input::Prompt> {
  static prompt_input::Prompt decode(const Json &value);
  static Json encode(const prompt_input::Prompt &value);
};

}  // namespace lazycode::schema
