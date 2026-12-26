#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>

#include "schema/session.hpp"
#include "schema/session_errors.hpp"
#include "schema/session_inbox.hpp"
#include "schema/session_message.hpp"
#include "util/result.hpp"

namespace lazycode::schema::session_synthetic {

using SessionID = session_id::SessionID;
using MessageID = session_message::ID;

struct Input {
  SessionID sessionID;
  std::optional<MessageID> id;
  std::string text;
  std::optional<std::string> description;
  std::optional<std::map<std::string, Json>> metadata;
  std::optional<session_inbox::Delivery> delivery;
  std::optional<bool> resume;
};

struct AdmitRequest {
  MessageID id;
  SessionID sessionID;
  session_inbox::ItemSynthetic item;
  // Absent when resume is false, matching upstream's `wake: undefined`.
  std::optional<bool> wake;
};

// SessionInbox.LifecycleConflict.
struct LifecycleConflict {
  MessageID id;

  bool operator==(const LifecycleConflict &) const = default;
};

// The errors SessionInbox.admit can fail with.
using AdmitError = std::variant<session_errors::NotFoundError, LifecycleConflict>;

// The services Session.synthetic calls. Store lookup returns the session's
// current info; admit returns the admitted (or reconciled) inbox item.
struct Services {
  std::function<std::optional<session::Info>(const SessionID &sessionID)> get;
  std::function<Result<session_inbox::Info, AdmitError>(const AdmitRequest &request)> admit;
  std::function<void(const SessionID &sessionID)> poke;
};

using Error = std::variant<session_errors::NotFoundError, session_errors::SyntheticConflictError>;

// Awaits nothing at this layer: looks up the session, admits a synthetic inbox
// item with default steer delivery and a fresh msg_ id unless supplied, maps an
// inbox lifecycle conflict to SyntheticConflictError, and pokes the drain unless
// resume is false or the session has a staged revert.
Result<session_inbox::Info, Error> make(const Input &input, const Services &services);

}  // namespace lazycode::schema::session_synthetic
