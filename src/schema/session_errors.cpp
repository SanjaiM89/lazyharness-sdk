#include "schema/session_errors.hpp"

namespace lazycode::schema::session_errors {

std::string FolderNotFoundError::message() const {
  return "Session folder " + directory +
         " no longer exists. Move this session to an existing folder with session.move or recreate it, then retry.";
}

std::string InvalidListCursorError::message() const { return "Invalid cursor"; }

std::string ForkEmptyError::message() const { return "Cannot fork empty session: " + sessionID; }

std::string MessageDecodeError::message() const {
  return "Failed to decode message " + messageID + " in session " + sessionID;
}

std::string AgentNotFoundError::message() const { return "Agent not found: \"" + agent + "\""; }

std::string StepFailedError::message() const { return error.message; }

std::string ClosedError::message() const { return "Session is closed and read-only: " + sessionID; }

}  // namespace lazycode::schema::session_errors

namespace lazycode::schema {
namespace se = session_errors;

namespace {

void requireTag(ObjectDecoder &fields, std::string_view expected) {
  if (fields.required<std::string>("_tag") != expected) {
    fields.fail("_tag", "expected " + std::string(expected));
  }
}

se::SessionID requireSessionID(ObjectDecoder &fields, std::string_view key) {
  se::SessionID value = fields.required<std::string>(key);
  if (!session_id::isValid(value)) fields.fail(key, "expected a ses session id");
  return value;
}

se::MessageID requireMessageID(ObjectDecoder &fields, std::string_view key) {
  se::MessageID value = fields.required<std::string>(key);
  if (!session_message::isValidID(value)) fields.fail(key, "expected a msg_ message id");
  return value;
}

Json tagOnly(std::string_view tag) {
  Json out = Json::object();
  out["_tag"] = tag;
  return out;
}

}  // namespace

se::NotFoundError Codec<se::NotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::NotFoundError::type);
  se::NotFoundError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  return out;
}

Json Codec<se::NotFoundError>::encode(const se::NotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = se::NotFoundError::type;
  out["sessionID"] = value.sessionID;
  return out;
}

se::FolderNotFoundError Codec<se::FolderNotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::FolderNotFoundError::type);
  se::FolderNotFoundError out;
  out.directory = fields.required<std::string>("directory");
  return out;
}

Json Codec<se::FolderNotFoundError>::encode(const se::FolderNotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = se::FolderNotFoundError::type;
  out["directory"] = value.directory;
  return out;
}

se::InvalidListCursorError Codec<se::InvalidListCursorError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::InvalidListCursorError::type);
  return se::InvalidListCursorError{};
}

Json Codec<se::InvalidListCursorError>::encode(const se::InvalidListCursorError &) {
  return tagOnly(se::InvalidListCursorError::type);
}

se::MessageNotFoundError Codec<se::MessageNotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::MessageNotFoundError::type);
  se::MessageNotFoundError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.messageID = requireMessageID(fields, "messageID");
  return out;
}

Json Codec<se::MessageNotFoundError>::encode(const se::MessageNotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = se::MessageNotFoundError::type;
  out["sessionID"] = value.sessionID;
  out["messageID"] = value.messageID;
  return out;
}

se::ForkEmptyError Codec<se::ForkEmptyError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::ForkEmptyError::type);
  se::ForkEmptyError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  return out;
}

Json Codec<se::ForkEmptyError>::encode(const se::ForkEmptyError &value) {
  Json out = Json::object();
  out["_tag"] = se::ForkEmptyError::type;
  out["sessionID"] = value.sessionID;
  return out;
}

se::MessageDecodeError Codec<se::MessageDecodeError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::MessageDecodeError::type);
  se::MessageDecodeError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.messageID = requireMessageID(fields, "messageID");
  return out;
}

Json Codec<se::MessageDecodeError>::encode(const se::MessageDecodeError &value) {
  Json out = Json::object();
  out["_tag"] = se::MessageDecodeError::type;
  out["sessionID"] = value.sessionID;
  out["messageID"] = value.messageID;
  return out;
}

se::AgentNotFoundError Codec<se::AgentNotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::AgentNotFoundError::type);
  se::AgentNotFoundError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.agent = fields.required<std::string>("agent");
  return out;
}

Json Codec<se::AgentNotFoundError>::encode(const se::AgentNotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = se::AgentNotFoundError::type;
  out["sessionID"] = value.sessionID;
  out["agent"] = value.agent;
  return out;
}

se::StepFailedError Codec<se::StepFailedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::StepFailedError::type);
  se::StepFailedError out;
  out.error = fields.required<session_error::Error>("error");
  return out;
}

Json Codec<se::StepFailedError>::encode(const se::StepFailedError &value) {
  Json out = Json::object();
  out["_tag"] = se::StepFailedError::type;
  out["error"] = encodeValue(value.error);
  return out;
}

se::PromptConflictError Codec<se::PromptConflictError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::PromptConflictError::type);
  se::PromptConflictError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.messageID = requireMessageID(fields, "messageID");
  return out;
}

Json Codec<se::PromptConflictError>::encode(const se::PromptConflictError &value) {
  Json out = Json::object();
  out["_tag"] = se::PromptConflictError::type;
  out["sessionID"] = value.sessionID;
  out["messageID"] = value.messageID;
  return out;
}

se::SyntheticConflictError Codec<se::SyntheticConflictError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::SyntheticConflictError::type);
  se::SyntheticConflictError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.inputID = requireMessageID(fields, "inputID");
  return out;
}

Json Codec<se::SyntheticConflictError>::encode(const se::SyntheticConflictError &value) {
  Json out = Json::object();
  out["_tag"] = se::SyntheticConflictError::type;
  out["sessionID"] = value.sessionID;
  out["inputID"] = value.inputID;
  return out;
}

se::AttachmentError Codec<se::AttachmentError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::AttachmentError::type);
  se::AttachmentError out;
  out.uri = fields.required<std::string>("uri");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<se::AttachmentError>::encode(const se::AttachmentError &value) {
  Json out = Json::object();
  out["_tag"] = se::AttachmentError::type;
  out["uri"] = value.uri;
  out["message"] = value.message;
  return out;
}

se::CompactionConflictError Codec<se::CompactionConflictError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::CompactionConflictError::type);
  se::CompactionConflictError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.inputID = requireMessageID(fields, "inputID");
  return out;
}

Json Codec<se::CompactionConflictError>::encode(const se::CompactionConflictError &value) {
  Json out = Json::object();
  out["_tag"] = se::CompactionConflictError::type;
  out["sessionID"] = value.sessionID;
  out["inputID"] = value.inputID;
  return out;
}

se::BusyError Codec<se::BusyError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::BusyError::type);
  se::BusyError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  return out;
}

Json Codec<se::BusyError>::encode(const se::BusyError &value) {
  Json out = Json::object();
  out["_tag"] = se::BusyError::type;
  out["sessionID"] = value.sessionID;
  return out;
}

se::InboxConflictError Codec<se::InboxConflictError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::InboxConflictError::type);
  se::InboxConflictError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.inboxID = requireMessageID(fields, "inboxID");
  return out;
}

Json Codec<se::InboxConflictError>::encode(const se::InboxConflictError &value) {
  Json out = Json::object();
  out["_tag"] = se::InboxConflictError::type;
  out["sessionID"] = value.sessionID;
  out["inboxID"] = value.inboxID;
  return out;
}

se::ShellStartError Codec<se::ShellStartError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::ShellStartError::type);
  se::ShellStartError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<se::ShellStartError>::encode(const se::ShellStartError &value) {
  Json out = Json::object();
  out["_tag"] = se::ShellStartError::type;
  out["sessionID"] = value.sessionID;
  out["message"] = value.message;
  return out;
}

se::SkillNotFoundError Codec<se::SkillNotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::SkillNotFoundError::type);
  se::SkillNotFoundError out;
  out.skill = fields.required<std::string>("skill");
  return out;
}

Json Codec<se::SkillNotFoundError>::encode(const se::SkillNotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = se::SkillNotFoundError::type;
  out["skill"] = value.skill;
  return out;
}

se::ClosedError Codec<se::ClosedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, se::ClosedError::type);
  se::ClosedError out;
  out.sessionID = requireSessionID(fields, "sessionID");
  return out;
}

Json Codec<se::ClosedError>::encode(const se::ClosedError &value) {
  Json out = Json::object();
  out["_tag"] = se::ClosedError::type;
  out["sessionID"] = value.sessionID;
  return out;
}

}  // namespace lazycode::schema
