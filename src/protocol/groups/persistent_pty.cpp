#include "protocol/groups/persistent_pty.hpp"

#include <map>
#include <string>
#include <string_view>

namespace lazycode::protocol::groups {

namespace {

bool matchesConnectPath(std::string_view pathname) {
  constexpr std::string_view prefix = "/api/experimental/persistent-pty/";
  constexpr std::string_view suffix = "/connect";
  if (!pathname.starts_with(prefix) || !pathname.ends_with(suffix)) return false;
  const std::string_view id = pathname.substr(prefix.size(), pathname.size() - prefix.size() - suffix.size());
  return !id.empty() && id.find('/') == std::string_view::npos;
}

}  // namespace

bool hasPersistentPtyConnectTicketURL(std::string_view pathname,
                                      const std::map<std::string, std::string> &query) {
  const auto ticket = query.find(std::string(PTY_CONNECT_TICKET_QUERY));
  return matchesConnectPath(pathname) && ticket != query.end() && !ticket->second.empty();
}

Group makePersistentPtyGroup() {
  Group group{"server.experimental", "persistentPty", "Prototype persistent PTY routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/terminal/read",
      .operationId = "experimental.persistentPty.read",
      .summary = "Read the session's most recently controlled terminal",
      .description = "Read the last physical rows without changing selection or taking control. Omitted "
                     "lines uses the live terminal height; larger counts include retained history. Blank rows "
                     "are preserved. Screen dimensions and cursor remain relative to the live screen. Returns "
                     "null when no current terminal exists. Selection is server-local and resets on restart. "
                     "Experimental: may change without compatibility guarantees.",
      .tags = {"persistentPty"},
      .params = {{"sessionID", "Session.ID"}},
      .query = {QueryParameter{"lines", "PersistentPty.ReadLines", std::nullopt, false,
                               "Number of trailing rows to read, up to 65535. Defaults to the live terminal "
                               "height; larger counts include retained history."}},
      .success = "{ data: PersistentPty.ReadResult | null }",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/session/:sessionID/terminal",
      .operationId = "experimental.persistentPty.list",
      .tags = {"persistentPty"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "{ data: Array<PersistentPty.Info> }",
      .errors = {"InvalidRequestError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/session/:sessionID/terminal",
      .operationId = "experimental.persistentPty.create",
      .tags = {"persistentPty"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "PersistentPty.CreateInput",
      .success = "{ data: PersistentPty.Info }",
      .errors = {"InvalidRequestError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/persistent-pty/shutdown",
      .operationId = "experimental.persistentPty.shutdown",
      .tags = {"persistentPty"},
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/persistent-pty/handoff",
      .operationId = "experimental.persistentPty.handoff",
      .tags = {"persistentPty"},
      .success = "{ handoff: PersistentPty.Handoff | null }",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/persistent-pty/:ptyID",
      .operationId = "experimental.persistentPty.get",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .success = "{ data: PersistentPty.Info }",
      .errors = {"PtyNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::put,
      .path = "/api/experimental/persistent-pty/:ptyID",
      .operationId = "experimental.persistentPty.update",
      .description = "Resize when size is present and rename when title is present; a null title clears "
                     "the user title so the shell's title shows again. Renaming fails with 501 while the "
                     "terminal service predates renaming.",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .requestBody = "PersistentPty.UpdateInput",
      .success = "{ data: PersistentPty.Info }",
      .errors = {"PtyNotFoundError", "ServiceUnavailableError", "PtyFeatureUnsupportedError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/persistent-pty/:ptyID/snapshot",
      .operationId = "experimental.persistentPty.snapshot",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .success = "{ data: PersistentPty.Snapshot }",
      .errors = {"PtyNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/persistent-pty/:ptyID",
      .operationId = "experimental.persistentPty.remove",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .errors = {"PtyNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/persistent-pty/:ptyID/connect-token",
      .operationId = "experimental.persistentPty.connectToken",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .success = "{ data: PtyTicket.ConnectToken }",
      .errors = {"ForbiddenError", "PtyNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = std::string(PERSISTENT_PTY_CONNECT_PATH),
      .operationId = "experimental.persistentPty.connect",
      .summary = "Connect to a persistent PTY",
      .description = "Stream persistent PTY output through the OpenCode server.",
      .tags = {"persistentPty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {QueryParameter{"attachment_id", "string", std::nullopt, false, std::nullopt},
                QueryParameter{"cursor", "string", std::nullopt, false, "Output offset to replay from. Defaults to 0."},
                QueryParameter{"role", "string", std::nullopt, false,
                               "Attach as controller (the default) or observer."},
                QueryParameter{"takeover", "string", std::nullopt, false,
                               "Set to true to take over control of the terminal."},
                QueryParameter{"input_protocol", "string", std::nullopt, false,
                               "Set to 1 to send framed input messages instead of raw terminal input."},
                QueryParameter{std::string(PTY_CONNECT_TICKET_QUERY), "string", std::nullopt, false,
                               "Single-use ticket from experimental.persistentPty.connectToken, which "
                               "authorizes the connection without the usual credentials."}},
      .success = "boolean",
      .errors = {"ForbiddenError", "PtyNotFoundError", "ServiceUnavailableError"},
      .extensions = Json{{"x-websocket", true}},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
