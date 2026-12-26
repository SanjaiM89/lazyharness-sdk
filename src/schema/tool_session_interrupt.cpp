#include "schema/tool_session_interrupt.hpp"

#include <utility>

namespace lazycode::schema::tool_session_interrupt {

const std::string &description() {
  static const std::string value = "Interrupt a session, and stop its background commands and subagents too.";
  return value;
}

const Json &inputSchema() {
  static const Json schema = Json{
      {"type", "object"},
      {"properties",
       {{"sessionID",
         {{"type", "string"}, {"description", "The session to interrupt."}}}}},
      {"required", {"sessionID"}},
      {"additionalProperties", false},
  };
  return schema;
}

Result<std::string, tool::Error> execute(const Input &input, const Context &context, Sessions sessions, Jobs jobs) {
  using Out = Result<std::string, tool::Error>;
  const std::string wrappedMessage = "Unable to interrupt session " + input.sessionID;
  const auto wrap = [&wrappedMessage](const session_errors::NotFoundError &error) {
    return Out::err(tool::Error{.message = wrappedMessage, .error = encodeValue(error)});
  };

  const auto target = sessions.get(input.sessionID);
  if (!target.hasValue()) return wrap(target.error());

  // Interrupting the caller or a session above it would stop this call and
  // the caller's own work.
  std::optional<session_id::SessionID> id = context.sessionID;
  while (id) {
    if (*id == input.sessionID) {
      return Out::err(tool::Error{.message = "A session can't interrupt itself or a session above it"});
    }
    const auto current = sessions.get(*id);
    if (!current.hasValue()) return wrap(current.error());
    id = current.value().parentID;
  }

  // Cancelled jobs send no completion notice, so nothing wakes these sessions
  // again. They're cancelled before the interrupt, so none finishes in
  // between, and after it, for any the last step started.
  const auto stop = [&](const auto &self, const session_id::SessionID &sessionID) -> void {
    if (jobs.cancelSession) jobs.cancelSession(sessionID);
    if (sessions.interrupt) sessions.interrupt(sessionID);
    if (jobs.cancelSession) jobs.cancelSession(sessionID);
    const ListResult children = sessions.list ? sessions.list(sessionID, 1000) : ListResult{};
    for (const ListedSession &child : children.data) self(self, child.id);
  };
  stop(stop, input.sessionID);

  return Out::ok("Interrupted session " + input.sessionID + ".");
}

}  // namespace lazycode::schema::tool_session_interrupt

namespace lazycode::schema {
namespace tsi = tool_session_interrupt;

tsi::Input Codec<tsi::Input>::decode(const Json &value) {
  ObjectDecoder fields(value);
  tsi::Input out;
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  return out;
}

Json Codec<tsi::Input>::encode(const tsi::Input &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  return out;
}

}  // namespace lazycode::schema
