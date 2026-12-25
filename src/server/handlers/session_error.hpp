#pragma once

#include <functional>
#include <string>

#include "protocol/errors.hpp"
#include "util/logging.hpp"

namespace lazycode::server::session_error {

// The core session/skill/snapshot error services are not ported yet, so their
// failure tags are mirrored as plain inputs with the same fields.
struct SessionNotFound {
  std::string sessionID;
};

struct SkillLoadFailedInput {
  std::string skill;
  std::string message;
};

struct MessageNotFound {
  std::string sessionID;
  std::string messageID;
};

struct MessageDecodeFailed {
  std::string sessionID;
  std::string messageID;
};

// A failure that is logged with an opaque reference and surfaced as an
// UnknownError carrying only that reference.
struct Failure {
  protocol::UnknownError error;
  util::logging::Record log;
};

protocol::SessionNotFoundError missingSession(const SessionNotFound &error);

protocol::SkillLoadError skillLoadFailed(const SkillLoadFailedInput &error);

protocol::MessageNotFoundError missingMessage(const MessageNotFound &error);

Failure failedMessageDecode(const MessageDecodeFailed &error);

/** Snapshot repositories are host state clients cannot repair, so surface only a log reference. */
using SnapshotFailureHandler = std::function<Failure(const schema::Json &cause)>;
SnapshotFailureHandler failedSnapshot(std::string operation, std::string sessionID);

}  // namespace lazycode::server::session_error
