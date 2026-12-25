#pragma once

#include <string>
#include <string_view>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/session_error.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::session_errors {

using SessionID = session_id::SessionID;
using MessageID = session_message::ID;
using AgentID = agent::ID;
using SkillID = skill::ID;

struct NotFoundError {
  static constexpr std::string_view type = "Session.NotFoundError";

  SessionID sessionID;

  bool operator==(const NotFoundError &) const = default;
};

struct FolderNotFoundError {
  static constexpr std::string_view type = "Session.FolderNotFoundError";

  std::string directory;

  std::string message() const;

  bool operator==(const FolderNotFoundError &) const = default;
};

struct InvalidListCursorError {
  static constexpr std::string_view type = "Session.InvalidListCursorError";

  std::string message() const;

  bool operator==(const InvalidListCursorError &) const = default;
};

struct MessageNotFoundError {
  static constexpr std::string_view type = "Session.MessageNotFoundError";

  SessionID sessionID;
  MessageID messageID;

  bool operator==(const MessageNotFoundError &) const = default;
};

struct ForkEmptyError {
  static constexpr std::string_view type = "Session.ForkEmptyError";

  SessionID sessionID;

  std::string message() const;

  bool operator==(const ForkEmptyError &) const = default;
};

struct MessageDecodeError {
  static constexpr std::string_view type = "Session.MessageDecodeError";

  SessionID sessionID;
  MessageID messageID;

  std::string message() const;

  bool operator==(const MessageDecodeError &) const = default;
};

struct AgentNotFoundError {
  static constexpr std::string_view type = "Session.AgentNotFoundError";

  SessionID sessionID;
  AgentID agent;

  std::string message() const;

  bool operator==(const AgentNotFoundError &) const = default;
};

struct StepFailedError {
  static constexpr std::string_view type = "Session.StepFailedError";

  session_error::Error error;

  std::string message() const;

  bool operator==(const StepFailedError &) const = default;
};

struct PromptConflictError {
  static constexpr std::string_view type = "Session.PromptConflictError";

  SessionID sessionID;
  MessageID messageID;

  bool operator==(const PromptConflictError &) const = default;
};

struct SyntheticConflictError {
  static constexpr std::string_view type = "Session.SyntheticConflictError";

  SessionID sessionID;
  MessageID inputID;

  bool operator==(const SyntheticConflictError &) const = default;
};

struct AttachmentError {
  static constexpr std::string_view type = "Session.AttachmentError";

  std::string uri;
  std::string message;

  bool operator==(const AttachmentError &) const = default;
};

struct CompactionConflictError {
  static constexpr std::string_view type = "Session.CompactionConflictError";

  SessionID sessionID;
  MessageID inputID;

  bool operator==(const CompactionConflictError &) const = default;
};

struct BusyError {
  static constexpr std::string_view type = "Session.BusyError";

  SessionID sessionID;

  bool operator==(const BusyError &) const = default;
};

struct InboxConflictError {
  static constexpr std::string_view type = "Session.InboxConflictError";

  SessionID sessionID;
  MessageID inboxID;

  bool operator==(const InboxConflictError &) const = default;
};

// A user shell command that could not start, for example because the session's
// workspace failed to wake.
struct ShellStartError {
  static constexpr std::string_view type = "Session.ShellStartError";

  SessionID sessionID;
  std::string message;

  bool operator==(const ShellStartError &) const = default;
};

struct SkillNotFoundError {
  static constexpr std::string_view type = "Session.SkillNotFoundError";

  SkillID skill;

  bool operator==(const SkillNotFoundError &) const = default;
};

struct ClosedError {
  static constexpr std::string_view type = "Session.ClosedError";

  SessionID sessionID;

  std::string message() const;

  bool operator==(const ClosedError &) const = default;
};

}  // namespace lazycode::schema::session_errors

namespace lazycode::schema {

template <>
struct Codec<session_errors::NotFoundError> {
  static session_errors::NotFoundError decode(const Json &value);
  static Json encode(const session_errors::NotFoundError &value);
};

template <>
struct Codec<session_errors::FolderNotFoundError> {
  static session_errors::FolderNotFoundError decode(const Json &value);
  static Json encode(const session_errors::FolderNotFoundError &value);
};

template <>
struct Codec<session_errors::InvalidListCursorError> {
  static session_errors::InvalidListCursorError decode(const Json &value);
  static Json encode(const session_errors::InvalidListCursorError &value);
};

template <>
struct Codec<session_errors::MessageNotFoundError> {
  static session_errors::MessageNotFoundError decode(const Json &value);
  static Json encode(const session_errors::MessageNotFoundError &value);
};

template <>
struct Codec<session_errors::ForkEmptyError> {
  static session_errors::ForkEmptyError decode(const Json &value);
  static Json encode(const session_errors::ForkEmptyError &value);
};

template <>
struct Codec<session_errors::MessageDecodeError> {
  static session_errors::MessageDecodeError decode(const Json &value);
  static Json encode(const session_errors::MessageDecodeError &value);
};

template <>
struct Codec<session_errors::AgentNotFoundError> {
  static session_errors::AgentNotFoundError decode(const Json &value);
  static Json encode(const session_errors::AgentNotFoundError &value);
};

template <>
struct Codec<session_errors::StepFailedError> {
  static session_errors::StepFailedError decode(const Json &value);
  static Json encode(const session_errors::StepFailedError &value);
};

template <>
struct Codec<session_errors::PromptConflictError> {
  static session_errors::PromptConflictError decode(const Json &value);
  static Json encode(const session_errors::PromptConflictError &value);
};

template <>
struct Codec<session_errors::SyntheticConflictError> {
  static session_errors::SyntheticConflictError decode(const Json &value);
  static Json encode(const session_errors::SyntheticConflictError &value);
};

template <>
struct Codec<session_errors::AttachmentError> {
  static session_errors::AttachmentError decode(const Json &value);
  static Json encode(const session_errors::AttachmentError &value);
};

template <>
struct Codec<session_errors::CompactionConflictError> {
  static session_errors::CompactionConflictError decode(const Json &value);
  static Json encode(const session_errors::CompactionConflictError &value);
};

template <>
struct Codec<session_errors::BusyError> {
  static session_errors::BusyError decode(const Json &value);
  static Json encode(const session_errors::BusyError &value);
};

template <>
struct Codec<session_errors::InboxConflictError> {
  static session_errors::InboxConflictError decode(const Json &value);
  static Json encode(const session_errors::InboxConflictError &value);
};

template <>
struct Codec<session_errors::ShellStartError> {
  static session_errors::ShellStartError decode(const Json &value);
  static Json encode(const session_errors::ShellStartError &value);
};

template <>
struct Codec<session_errors::SkillNotFoundError> {
  static session_errors::SkillNotFoundError decode(const Json &value);
  static Json encode(const session_errors::SkillNotFoundError &value);
};

template <>
struct Codec<session_errors::ClosedError> {
  static session_errors::ClosedError decode(const Json &value);
  static Json encode(const session_errors::ClosedError &value);
};

}  // namespace lazycode::schema
