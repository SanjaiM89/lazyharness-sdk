#pragma once

#include "schema/agent.hpp"
#include "schema/permission.hpp"
#include "schema/session.hpp"

namespace lazycode::schema::automation_author {

// Mirrors ReturnType<typeof Permission.invocation>: the requester fields of a
// permission request made by a tool call.
struct Invocation {
  session::ID sessionID;
  agent::ID agent;
  permission::Source source;

  bool operator==(const Invocation &) const = default;
};

inline Invocation invocation(const session::ID &sessionID, const agent::ID &agent,
                             const std::string &messageID, const std::string &toolCallID) {
  return Invocation{sessionID, agent, permission::Source{.messageID = messageID, .id = toolCallID}};
}

// A tool call belongs to the model request that issued it, even if the Session
// has since switched agents.
inline bool matchesAuthor(const session::Info &owner, const agent::Info *agent, const Invocation &invocation) {
  return invocation.sessionID == owner.id && agent != nullptr && invocation.agent == agent->id;
}

}  // namespace lazycode::schema::automation_author
