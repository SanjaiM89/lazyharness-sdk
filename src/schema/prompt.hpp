#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::prompt {

struct PromptMention {
  double start = 0;
  double end = 0;
  std::string text;

  bool operator==(const PromptMention &) const = default;
};

struct InlineSource {
  bool operator==(const InlineSource &) const = default;
};

struct UriSource {
  std::string uri;

  bool operator==(const UriSource &) const = default;
};

using FileSource = std::variant<InlineSource, UriSource>;

// Standard base64: a multiple of four characters, then only the alphabet and
// up to two trailing '='.
using Base64 = std::string;
bool isValidBase64(std::string_view value);

struct FileAttachment {
  Base64 data;
  std::string mime;
  FileSource source;
  std::optional<std::string> name;
  std::optional<std::string> description;
  std::optional<PromptMention> mention;

  bool operator==(const FileAttachment &) const = default;
};

// media: and the lowercase hex SHA-256 of a stored blob's bytes.
using MediaRef = std::string;
bool isValidMediaRef(std::string_view value);

// An attachment whose bytes stay on the server.
struct MediaFileAttachment {
  std::string mime;
  FileSource source;
  std::optional<std::string> name;
  std::optional<std::string> description;
  std::optional<PromptMention> mention;
  MediaRef uri;
  std::optional<int64_t> bytes;
  std::optional<int64_t> width;
  std::optional<int64_t> height;

  bool operator==(const MediaFileAttachment &) const = default;
};

using Attachment = std::variant<FileAttachment, MediaFileAttachment>;

// An agent @-mentioned in the prompt, such as @explore.
struct AgentAttachment {
  std::string name;
  std::optional<PromptMention> mention;

  bool operator==(const AgentAttachment &) const = default;
};

struct SkillAttachment {
  skill::ID id;
  skill::Name name;
  std::optional<std::string> text;
  std::optional<PromptMention> mention;

  bool operator==(const SkillAttachment &) const = default;
};

struct Prompt {
  std::string text;
  std::optional<std::vector<FileAttachment>> files;
  std::optional<std::vector<AgentAttachment>> agents;
  std::optional<std::vector<SkillAttachment>> skills;

  bool operator==(const Prompt &) const = default;

  static Prompt fromUserMessage(const Prompt &input) { return input; }
};

}  // namespace lazycode::schema::prompt

namespace lazycode::schema {

template <>
struct Codec<prompt::PromptMention> {
  static prompt::PromptMention decode(const Json &value);
  static Json encode(const prompt::PromptMention &value);
};

template <>
struct Codec<prompt::FileSource> {
  static prompt::FileSource decode(const Json &value);
  static Json encode(const prompt::FileSource &value);
};

template <>
struct Codec<prompt::FileAttachment> {
  static prompt::FileAttachment decode(const Json &value);
  static Json encode(const prompt::FileAttachment &value);
};

template <>
struct Codec<prompt::MediaFileAttachment> {
  static prompt::MediaFileAttachment decode(const Json &value);
  static Json encode(const prompt::MediaFileAttachment &value);
};

template <>
struct Codec<prompt::AgentAttachment> {
  static prompt::AgentAttachment decode(const Json &value);
  static Json encode(const prompt::AgentAttachment &value);
};

template <>
struct Codec<prompt::SkillAttachment> {
  static prompt::SkillAttachment decode(const Json &value);
  static Json encode(const prompt::SkillAttachment &value);
};

template <>
struct Codec<prompt::Prompt> {
  static prompt::Prompt decode(const Json &value);
  static Json encode(const prompt::Prompt &value);
};

}  // namespace lazycode::schema
