#pragma once

#include "schema/session.hpp"

namespace lazycode::schema::session_affinity {

// The Session ID that groups model requests for provider cache routing:
// children share the parent's, forks the fork source's.
inline session::ID get(const session::Info &session) {
  if (session.parentID) return *session.parentID;
  if (session.fork) return session.fork->sessionID;
  return session.id;
}

}  // namespace lazycode::schema::session_affinity
