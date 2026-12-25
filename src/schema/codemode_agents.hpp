#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/instructions.hpp"
#include "schema/session_metadata.hpp"

namespace lazycode::schema::codemode_agents {

using Metadata = session_metadata::SessionMetadata;

// Key stored in a child session's metadata when started by Code Mode's `agent()` or `agent.start()`.
inline constexpr std::string_view METADATA_KEY = "codemodeAgent";

// The tool an `agent()` child with a schema returns its result through. Only those children see it.
inline constexpr std::string_view OUTPUT_TOOL = "structured_output";

inline constexpr std::string_view INSTRUCTIONS_KEY = "core/codemode-agents";

struct SessionMarker {
  std::string childID;
  // "agent" for a durable `agent()` child, "worker" for an `agent.start()` handle.
  // Absent on markers written before durable `agent()`, which behave as workers.
  std::optional<std::string> kind;
  // The Code Mode run that started this `agent()` child.
  std::optional<std::string> runID;
  bool structured = false;
  std::optional<Json> schema;
  std::optional<bool> wrapped;
  std::optional<bool> closed;

  bool operator==(const SessionMarker &) const = default;
};

// Reads the marker written on a child session created by `agent()` or `agent.start()`, ignoring inherited parent
// markers.
std::optional<SessionMarker> sessionMarker(const std::string &sessionID,
                                           const std::optional<Metadata> &metadata);

// Process-local registries for live worker handles in this process and sessions currently being torn down.
void openWorker(const std::string &sessionID);
void releaseWorker(const std::string &sessionID);
bool isOpenWorker(const std::string &sessionID);
// Snapshots the worker sessions this process holds open handles for.
std::set<std::string> openWorkerIDs();

// True when this worker session has been durably marked closed.
bool isClosedWorker(const std::string &sessionID, const std::optional<Metadata> &metadata);

// A session's metadata with its Code Mode marker closed, keeping whatever else the metadata carries.
Metadata closedMetadata(const std::string &sessionID, const std::optional<Metadata> &metadata);

struct SessionRef {
  std::string id;
  std::optional<std::string> parentID;
  std::optional<Metadata> metadata;
};

// Whether a session is an `agent.start()` worker (or a legacy child marker), from the marker a restart persisted.
bool isWorkerSession(const SessionRef &session);

void markStopping(const std::string &sessionID);
void unmarkStopping(const std::string &sessionID);
bool isStopping(const std::string &sessionID);

// A failed agent() or llm() call. `limit` marks a usage, quota or rate limit.
struct CallError {
  static constexpr std::string_view type = "CodeModeAgents.CallError";

  std::string message;
  bool limit = false;

  bool operator==(const CallError &) const = default;
};

// The short guide to agent(), agent.start() and llm(), sent while the session's Code Mode has them.
std::string_view guide();
std::string_view llmOnlyGuide();
::lazycode::util::instructions::List instructions(bool enabled, bool canSpawnAgents = true);

// A row for the execute call's progress, like fetch's: which global ran, and with what.
Json display(const std::string &name, const Json &args);

}  // namespace lazycode::schema::codemode_agents

namespace lazycode::schema {

template <>
struct Codec<codemode_agents::CallError> {
  static codemode_agents::CallError decode(const Json &value);
  static Json encode(const codemode_agents::CallError &value);
};

}  // namespace lazycode::schema
