#include "protocol/groups/session.hpp"

#include <utility>
#include <vector>

namespace lazycode::protocol::groups {

Group makeSessionGroup() {
  Group group{"server.session", "session", "Experimental session routes.", {}};
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session",
      .operationId = "session.list",
      .summary = "List sessions",
      .description = "Retrieve sessions in the requested order. Items keep that order across pages; use cursor.next or cursor.previous to move through the ordered list.",
      .tags = {"session"},
      .query = {{"query", "SessionsQuery"}},
      .success = "object",
      .errors = {"InvalidCursorError", "InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/stats",
      .operationId = "experimental.session.stats",
      .summary = "Get session statistics",
      .description = "Aggregate local session activity, usage, and tool reliability for a time range.",
      .tags = {"session"},
      .success = "object",
      .errors = {"InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session",
      .operationId = "session.create",
      .summary = "Create session",
      .description = "Create a session at the requested location. A parentID creates a linked child session at its parent's location.",
      .tags = {"session"},
      .requestBody = "object",
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/session/import",
      .operationId = "experimental.session.import",
      .summary = "Import session",
      .description = "Import a projected session transcript at the requested location. Accepts transcripts exported by earlier releases. If parentID is supplied, the parent session must already exist; import parents before children.",
      .tags = {"session"},
      .requestBody = "object",
      .success = "object",
      .errors = {"ConflictError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/export",
      .operationId = "experimental.session.export",
      .summary = "Export session",
      .description = "Export a complete projected session transcript.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/active",
      .operationId = "session.active",
      .summary = "List active sessions",
      .description = "List the sessions whose agent is running right now in this server process. Sessions missing from the result are idle.",
      .tags = {"session"},
      .success = "object",
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID",
      .operationId = "session.get",
      .summary = "Get session",
      .description = "Retrieve a session by ID.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/session/:sessionID",
      .operationId = "session.remove",
      .summary = "Delete session",
      .description = "Delete a session and its child sessions.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/fork",
      .operationId = "session.fork",
      .summary = "Fork session",
      .description = "Create a child session with this session's history before a message. Omit before to copy the full history.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"SessionNotFoundError", "MessageNotFoundError", "InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/agent",
      .operationId = "session.switchAgent",
      .summary = "Switch session agent",
      .description = "Change the agent the session uses from its next model call on.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/model",
      .operationId = "session.switchModel",
      .summary = "Switch session model",
      .description = "Change the model the session uses from its next model call on.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::patch,
      .path = "/api/session/:sessionID",
      .operationId = "session.update",
      .summary = "Update session",
      .description = "Update mutable session properties.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError", "LocationNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/move",
      .operationId = "session.move",
      .summary = "Move session",
      .description = "Move a session to another project directory at the requested delivery boundary.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError", "InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/prompt",
      .operationId = "session.prompt",
      .summary = "Send message",
      .description = "Send a user message and start the agent unless resume is false. Returns once the message is queued, not when the agent finishes: wait with POST /api/experimental/session/:sessionID/wait or the session.execution.* events, then read the reply with GET /api/session/:sessionID/message.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"ConflictError", "InvalidRequestError", "SessionNotFoundError", "SkillLoadError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/command",
      .operationId = "session.command",
      .summary = "Run command",
      .description = "Run a named command in the session. Most commands send a prompt, so like session.prompt this returns before the agent finishes.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError", "CommandNotFoundError", "CommandExecutionError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/session/:sessionID/skill",
      .operationId = "experimental.session.skill",
      .summary = "Activate skill",
      .description = "Activate a skill for a session by appending a skill message and resuming execution.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"ConflictError", "SessionNotFoundError", "SkillNotFoundError", "SkillLoadError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/synthetic",
      .operationId = "session.synthetic",
      .summary = "Add synthetic message",
      .description = "Add a message the model reads as user input but the user didn't type, such as a notification. Starts the agent unless resume is false or the session has a staged revert.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"ConflictError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/shell",
      .operationId = "session.shell",
      .summary = "Run shell command",
      .description = "Execute one shell command in the session's working directory. Emits a shell.started event before execution and a shell.ended event with the merged output after.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"ConflictError", "SessionNotFoundError", "ServiceUnavailableError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/compact",
      .operationId = "session.compact",
      .summary = "Compact session",
      .description = "Queue a summary of the session's history. Steers by default: it runs before the next model call, ahead of queued messages.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"ConflictError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/session/:sessionID/wait",
      .operationId = "experimental.session.wait",
      .summary = "Wait for session",
      .description = "Wait until the session's agent stops running in this server process. Returns at once when idle. Experimental: may change without compatibility guarantees.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .errors = {"SessionNotFoundError", "ServiceUnavailableError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/revert/stage",
      .operationId = "session.revert.stage",
      .summary = "Stage session revert",
      .description = "Stage or move a reversible session boundary and optionally apply its file changes.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"MessageNotFoundError", "SessionNotFoundError", "SessionBusyError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/session/:sessionID/revert",
      .operationId = "session.revert.clear",
      .summary = "Clear staged revert",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .errors = {"SessionNotFoundError", "SessionBusyError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/revert/commit",
      .operationId = "session.revert.commit",
      .summary = "Commit staged revert",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .errors = {"SessionNotFoundError", "SessionBusyError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/context/usage",
      .operationId = "experimental.session.contextUsage",
      .summary = "Get session context usage",
      .description = "Experimental: may change without compatibility guarantees. Compute per-step provider-delta context occupancy and bucket breakdown for a session's active epoch.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/context/raw",
      .operationId = "experimental.session.contextRaw",
      .summary = "Get ordered raw session context index",
      .description = "Experimental: may change without compatibility guarantees. Return a lightweight wire-ordered index of system prompt slices, tool definitions, and active epoch messages.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/asset",
      .operationId = "experimental.session.asset",
      .summary = "List session assets",
      .description = "Experimental: may change without compatibility guarantees. Behind the session_asset flag; 503 while it is off. List the images, videos, audio files and documents a session's transcript shows, oldest first: user attachments, tool files, documents the read tool read, generated media, files finished replies name that exist, and media files and documents the write tool wrote. Text files, as Markdown, plain text and code, are not listed. Leaves out messages at or after a staged revert. session.asset.added, session.asset.updated and session.asset.removed events keep a listed session current; staging or clearing a revert changes what this returns without them, so list again on session.revert.staged and session.revert.cleared.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "ServiceUnavailableError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/context",
      .operationId = "session.context",
      .summary = "Get session context",
      .description = "Retrieve the active context messages for a session (all messages after the last compaction).",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "UnknownError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/diff",
      .operationId = "session.diff",
      .summary = "Diff session turns",
      .description = "Structured per-file diffs of the files a turn changed. A turn runs from the first prompt after the session was last idle until its next idle marker, so prompts steered in while it was busy belong to the same turn; `to` extends the range through a later turn. Compares the range's first recorded snapshot with its last; a step still running in the active session compares against the working copy. Ranges that span a location change are rejected. In sessions without any idle marker, a prompt's turn spans until the next user message.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"InvalidRequestError", "MessageNotFoundError", "SessionNotFoundError", "UnknownError", "LocationNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/inbox",
      .operationId = "session.inbox.list",
      .summary = "List session inbox",
      .description = "List user, synthetic, compaction and move items not yet delivered to the agent, oldest first. Delivered user and synthetic items move to session.message.list.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/session/:sessionID/inbox/:inboxID",
      .operationId = "session.inbox.cancel",
      .summary = "Cancel inbox input",
      .description = "Cancel an inbox item that has not yet been delivered. Unavailable items are a no-op.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"inboxID", "SessionInbox.ID"}},
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::patch,
      .path = "/api/session/:sessionID/inbox/:inboxID",
      .operationId = "session.inbox.update",
      .summary = "Update inbox item",
      .description = "Change a pending inbox item's delivery mode. Steering wakes session execution.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"inboxID", "SessionInbox.ID"}},
      .requestBody = "object",
      .errors = {"ConflictError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/instructions/entries",
      .operationId = "experimental.session.instructions.entry.list",
      .summary = "List instruction entries",
      .description = "List API-managed instruction entries attached to the session.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::put,
      .path = "/api/experimental/session/:sessionID/instructions/entries/:key",
      .operationId = "experimental.session.instructions.entry.put",
      .summary = "Put instruction entry",
      .description = "Attach or replace one durable instruction entry. Changes announce as updates at the next step boundary.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"key", "string"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError", "ValueTooLargeError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/session/:sessionID/instructions/entries/:key",
      .operationId = "experimental.session.instructions.entry.remove",
      .summary = "Remove instruction entry",
      .description = "Remove one instruction entry; the removal is announced to the model at the next step boundary.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"key", "string"}},
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/generate",
      .operationId = "session.generate",
      .summary = "Generate text from session context",
      .description = "Generate transient text from the current session context without mutating session history. Its tokens and cost count toward the session's totals.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .success = "object",
      .errors = {"SessionNotFoundError", "InvalidRequestError", "SkillLoadError", "ServiceUnavailableError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/log",
      .operationId = "experimental.session.log",
      .summary = "Read the session log",
      .description = "Experimental durable session event log. Reads events after an exclusive aggregate sequence and continues with live events when follow=true.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "HttpApiSchema.StreamSse",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/interrupt",
      .operationId = "session.interrupt",
      .summary = "Interrupt session execution",
      .description = "Stop the session's agent if it is running in this server process; interrupted=false means nothing was running. With resume=true it continues with pending steer items, compaction and moves, while queued messages keep waiting.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/background",
      .operationId = "session.background",
      .summary = "Background blocking session tools",
      .description = "Move active foreground backgroundable tools for this session into background observation. Idle requests are a no-op.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/message/:messageID",
      .operationId = "session.message.get",
      .summary = "Get session message",
      .description = "Retrieve one message of the session by ID.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"messageID", "SessionMessage.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "MessageNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/form",
      .operationId = "session.form.list",
      .summary = "List session forms",
      .description = "Retrieve pending forms for a session.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/form",
      .operationId = "session.form.create",
      .summary = "Create session form",
      .description = "Create a form for a session.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "FormCreatePayload",
      .success = "object",
      .errors = {"SessionNotFoundError", "ConflictError", "InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/form/:formID",
      .operationId = "session.form.get",
      .summary = "Get session form",
      .description = "Retrieve a form and its current state for a session.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"formID", "Form.ID"}},
      .success = "object",
      .errors = {"SessionNotFoundError", "FormNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/form/:formID/reply",
      .operationId = "session.form.reply",
      .summary = "Reply to form",
      .description = "Submit an answer to a pending form.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"formID", "Form.ID"}},
      .requestBody = "Form.Reply",
      .errors = {"SessionNotFoundError", "FormAlreadySettledError", "FormInvalidAnswerError", "FormNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/session/:sessionID/form/:formID",
      .operationId = "session.form.cancel",
      .summary = "Cancel form",
      .description = "Cancel a pending form, optionally telling the asker why it was not answered.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}, {"formID", "Form.ID"}},
      .errors = {"SessionNotFoundError", "FormAlreadySettledError", "FormNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::put,
      .path = "/api/session/:sessionID/environment",
      .operationId = "session.environment",
      .summary = "Set session environment",
      .description = "Replace the process environment used by local shell commands for this session.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/view",
      .operationId = "session.view",
      .summary = "View session",
      .description = "Mark the idle transition observed by the viewer as viewed.",
      .tags = {"session"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "object",
      .errors = {"SessionNotFoundError"},
  });
  group.routes = std::move(out);
  return group;
}

}  // namespace lazycode::protocol::groups
