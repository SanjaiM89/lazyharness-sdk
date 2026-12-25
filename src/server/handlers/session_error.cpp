#include "server/handlers/session_error.hpp"

#include <utility>

#include "util/uuid.hpp"

namespace lazycode::server::session_error {
namespace {

constexpr const char *OPAQUE_MESSAGE = "Unexpected server error. Check server logs for details.";

std::string makeRef() { return "err_" + util::uuid().substr(0, 8); }

util::logging::Record errorRecord(const std::string &ref, const schema::Json &logMessage, const schema::Json *cause,
                                  schema::Json annotations) {
  util::logging::Record record;
  record.level = "ERROR";
  record.message = logMessage;
  if (cause) record.cause = *cause;
  record.annotations = std::move(annotations);
  record.annotations["ref"] = ref;
  return record;
}

}  // namespace

protocol::SessionNotFoundError missingSession(const SessionNotFound &error) {
  return protocol::SessionNotFoundError{error.sessionID, "Session not found: " + error.sessionID};
}

protocol::SkillLoadError skillLoadFailed(const SkillLoadFailedInput &error) {
  return protocol::SkillLoadError{error.skill, error.message};
}

protocol::MessageNotFoundError missingMessage(const MessageNotFound &error) {
  return protocol::MessageNotFoundError{error.sessionID, error.messageID, "Message not found: " + error.messageID};
}

Failure failedMessageDecode(const MessageDecodeFailed &error) {
  Failure failure;
  const std::string ref = makeRef();
  failure.error = protocol::UnknownError{OPAQUE_MESSAGE, ref};
  schema::Json annotations = schema::Json::object();
  annotations["sessionID"] = error.sessionID;
  annotations["messageID"] = error.messageID;
  failure.log = errorRecord(ref, "failed to decode session message", nullptr, std::move(annotations));
  return failure;
}

SnapshotFailureHandler failedSnapshot(std::string operation, std::string sessionID) {
  return [operation = std::move(operation), sessionID = std::move(sessionID)](const schema::Json &cause) {
    Failure failure;
    const std::string ref = makeRef();
    failure.error = protocol::UnknownError{OPAQUE_MESSAGE, ref};
    schema::Json annotations = schema::Json::object();
    annotations["sessionID"] = sessionID;
    failure.log = errorRecord(ref, "failed to " + operation, &cause, std::move(annotations));
    return failure;
  };
}

}  // namespace lazycode::server::session_error
