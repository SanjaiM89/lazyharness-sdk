#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/session_errors.hpp"
#include "schema/session_id.hpp"
#include "schema/tool.hpp"
#include "util/result.hpp"

namespace lazycode::schema::tool_session_interrupt {

inline constexpr std::string_view pluginID = "opencode.tool.session-interrupt";
inline constexpr std::string_view name = "interrupt";
inline constexpr std::string_view toolNamespace = "opencode.session";
inline constexpr bool codemode = true;

const std::string &description();
// The model-visible JSON Schema for Input.
const Json &inputSchema();

struct Input {
  session_id::SessionID sessionID;

  bool operator==(const Input &) const = default;
};

struct Context {
  session_id::SessionID sessionID;
};

// The fields the tool reads from Session.Info.
struct SessionRecord {
  std::optional<session_id::SessionID> parentID;

  bool operator==(const SessionRecord &) const = default;
};

struct ListedSession {
  session_id::SessionID id;

  bool operator==(const ListedSession &) const = default;
};

struct ListResult {
  std::vector<ListedSession> data;
};

struct Sessions {
  // Session.get: NotFoundError propagates and is wrapped as a ToolFailure.
  std::function<Result<SessionRecord, session_errors::NotFoundError>(const session_id::SessionID &)> get;
  std::function<void(const session_id::SessionID &)> interrupt;
  // Session.list({ parentID: sessionID, limit: 1000 }). Upstream dies on
  // list errors, so the callback returns the data directly.
  std::function<ListResult(const session_id::SessionID &parentID, int limit)> list;
};

struct Jobs {
  // Job.cancelSession(sessionID) with default options (not quiet).
  std::function<void(const session_id::SessionID &)> cancelSession;
};

// Executes the interrupt tool: checks the target exists, refuses to interrupt
// the caller or one of its ancestors, recursively cancels jobs and interrupts
// the target's session tree, and returns `Interrupted session <id>.`.
Result<std::string, tool::Error> execute(const Input &input, const Context &context, Sessions sessions, Jobs jobs);

}  // namespace lazycode::schema::tool_session_interrupt

namespace lazycode::schema {

template <>
struct Codec<tool_session_interrupt::Input> {
  static tool_session_interrupt::Input decode(const Json &value);
  static Json encode(const tool_session_interrupt::Input &value);
};

}  // namespace lazycode::schema
