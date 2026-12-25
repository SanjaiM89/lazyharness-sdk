#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/prompt.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::session_stored {

// Stored rows may reference a blob as media: and the lowercase hex SHA-256
// of its raw bytes. The blob row holds the bytes and size.
using Ref = prompt::MediaRef;

bool isValidRef(std::string_view value);

// The blob hash a Ref names.
std::string refHash(std::string_view value);

// The Ref naming a blob hash.
std::string ref(std::string_view hash);

// A user file whose bytes live in a blob.
struct FileRef {
  std::string mime;
  prompt::FileSource source;
  std::optional<std::string> name;
  std::optional<std::string> description;
  std::optional<prompt::PromptMention> mention;
  Ref uri;

  bool operator==(const FileRef &) const = default;
};

using File = std::variant<prompt::FileAttachment, FileRef>;

// A tool result file whose bytes live in a blob.
struct ToolFileRef {
  Ref uri;
  std::string mime;
  std::optional<std::string> name;

  bool operator==(const ToolFileRef &) const = default;
};

// A session_inbox user payload as stored, whose files may be refs.
struct UserPayload {
  std::string text;
  std::optional<std::vector<File>> files;
  std::optional<std::vector<prompt::AgentAttachment>> agents;
  std::optional<std::vector<prompt::SkillAttachment>> skills;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const UserPayload &) const = default;
};

// A session_message user as stored, whose files may be refs.
struct User {
  session_message::Base base;
  std::string text;
  std::optional<std::vector<File>> files;
  std::optional<std::vector<prompt::AgentAttachment>> agents;
  std::optional<std::vector<prompt::SkillAttachment>> skills;

  bool operator==(const User &) const = default;
};

}  // namespace lazycode::schema::session_stored

namespace lazycode::schema {

template <>
struct Codec<session_stored::FileRef> {
  static session_stored::FileRef decode(const Json &value);
  static Json encode(const session_stored::FileRef &value);
};

template <>
struct Codec<session_stored::File> {
  static session_stored::File decode(const Json &value);
  static Json encode(const session_stored::File &value);
};

template <>
struct Codec<session_stored::ToolFileRef> {
  static session_stored::ToolFileRef decode(const Json &value);
  static Json encode(const session_stored::ToolFileRef &value);
};

template <>
struct Codec<session_stored::UserPayload> {
  static session_stored::UserPayload decode(const Json &value);
  static Json encode(const session_stored::UserPayload &value);
};

template <>
struct Codec<session_stored::User> {
  static session_stored::User decode(const Json &value);
  static Json encode(const session_stored::User &value);
};

}  // namespace lazycode::schema
