#include "protocol/groups/automation.hpp"

namespace lazycode::protocol::groups {

namespace {

constexpr std::string_view EXPERIMENTAL =
    "Experimental: may change without compatibility guarantees. Set automations to false in the directory's "
    "config to disable access.";

std::string described(const std::string &description) { return description + " " + std::string(EXPERIMENTAL); }

std::vector<std::string> errors() { return {"AutomationNotFoundError", "ForbiddenError"}; }

std::vector<std::string> withErrors(std::vector<std::string> extra) {
  std::vector<std::string> out = errors();
  for (std::string &error : extra) out.push_back(std::move(error));
  return out;
}

Route itemRoute(Method method, const std::string &suffix, const std::string &operationId,
                const std::string &summary, const std::string &description,
                std::vector<std::string> routeErrors) {
  return Route{
      .method = method,
      .path = "/api/experimental/automation/:automationID" + suffix,
      .operationId = "experimental.automation." + operationId,
      .summary = summary,
      .description = described(description),
      .tags = {"experimental"},
      .params = {{"automationID", "Automation.ID"}},
      .errors = std::move(routeErrors),
  };
}

}  // namespace

std::vector<Route> automationEndpoints() {
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/automation",
      .operationId = "experimental.automation.create",
      .summary = "Create automation",
      .description = described(
          "Create an automation that sends a prompt, runs a Code Mode program, or runs a shell command at a "
          "time, every interval, or on a cron. Creating an MCP event watch requires the automation_create tool "
          "in a local session; a session ID over HTTP is not a watch authorization."),
      .tags = {"experimental"},
      .requestBody = "Automation.CreatePayload",
      .success = "{ data: Automation.Info }",
      .errors = {"InvalidRequestError", "SessionNotFoundError", "ForbiddenError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/automation",
      .operationId = "experimental.automation.list",
      .summary = "List automations",
      .description = described("List automations, oldest first."),
      .tags = {"experimental"},
      .query = {QueryParameter{"sessionID", "Session.ID", std::nullopt, false,
                               "Only automations created by this Session."},
                QueryParameter{"directory", "string", std::nullopt, false,
                               "Only automations in the project that owns this directory."}},
      .success = "{ data: Array<Automation.Info> }",
      .errors = {"SessionNotFoundError", "ForbiddenError", "InvalidRequestError"},
  });
  out.push_back(itemRoute(Method::get, "", "get", "Get automation", "Read one automation.", errors()));
  out.push_back(itemRoute(
      Method::patch, "", "update", "Update automation",
      "Update an automation in place, keeping its id, session, run count, and omitted fields. A new trigger or "
      "expires reactivates a done automation (a paused one stays paused), and runs in progress finish with the "
      "old settings. Updating an MCP event watch requires the automation_update tool in a local session.",
      withErrors({"InvalidRequestError", "SessionNotFoundError"})));
  out.back().requestBody = "Automation.UpdatePayload";
  out.back().success = "{ data: Automation.Info }";
  out.push_back(itemRoute(Method::post, "/pause", "pause", "Pause automation",
                          "Stop an automation from running until it is resumed.", errors()));
  out.back().success = "{ data: Automation.Info }";
  out.push_back(itemRoute(
      Method::post, "/resume", "resume", "Resume automation",
      "Resume a paused automation. A missed `at` runs once; repeating timers resume at their next slot. Event "
      "watches request replay from their saved cursor.",
      errors()));
  out.back().success = "{ data: Automation.Info }";
  out.push_back(itemRoute(
      Method::post, "/run", "run", "Run automation now",
      "Run an active timer automation once now. Its schedule stays as it was, so it still runs at its next "
      "slot. Event automations run only when their event arrives.",
      withErrors({"InvalidRequestError"})));
  out.back().success = "{ data: Automation.Info }";
  out.push_back(itemRoute(Method::delete_, "", "delete", "Delete automation", "Delete an automation.", errors()));
  return out;
}

}  // namespace lazycode::protocol::groups
