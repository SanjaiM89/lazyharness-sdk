#include "protocol/groups/integration.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

namespace {

Route integrationRoute(Method method, const std::string &path, const std::string &operationId,
                        const std::string &summary, const std::string &description) {
  return Route{
      .method = method,
      .path = "/api/" + path,
      .operationId = operationId,
      .summary = summary,
      .description = description,
      .tags = {"integration"},
      .query = {locationQueryParameter()},
  };
}

}  // namespace

Group makeIntegrationGroup() {
  Group group{"server.integration", "integration", "Integration discovery and authentication routes.", {}};
  group.routes.push_back(integrationRoute(Method::get, "integration", "integration.list", "List integrations",
                                          "Retrieve available integrations and their authentication methods."));
  group.routes.back().success = "Location.Response<Array<Integration.Info>>";

  group.routes.push_back(integrationRoute(Method::get, "integration/:integrationID", "integration.get",
                                          "Get integration",
                                          "Retrieve one integration and its authentication methods."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}};
  group.routes.back().success = "Location.Response<Integration.Info>";
  group.routes.back().errors = {"IntegrationNotFoundError"};

  group.routes.push_back(integrationRoute(Method::post, "experimental/integration/wellknown",
                                          "experimental.integration.wellknown.add", "Add wellknown integration",
                                          "Discover and persist an experimental wellknown integration source."));
  group.routes.back().requestBody = "{ url: string }";
  group.routes.back().errors = {"InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::post, "integration/:integrationID/connect/key",
                                          "integration.connect.key", "Connect with key",
                                          "Run a key authentication method and store the resulting credential."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}};
  group.routes.back().requestBody = "{ key: string, answer?: Form.Answer, label?: string }";
  group.routes.back().errors = {"IntegrationNotFoundError", "InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::post, "integration/:integrationID/connect/external",
                                          "integration.connect.external", "Connect with external credentials",
                                          "Run an external authentication method and store a reference to its "
                                          "credential source."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}};
  group.routes.back().requestBody = "{ methodID: Integration.MethodID, answer?: Form.Answer, label?: string }";
  group.routes.back().errors = {"IntegrationNotFoundError", "InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::post, "integration/:integrationID/connect/oauth",
                                          "integration.oauth.connect", "Begin OAuth connection",
                                          "Start an OAuth attempt and return the authorization details."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}};
  group.routes.back().requestBody = "{ methodID: Integration.MethodID, answer?: Form.Answer, label?: string }";
  group.routes.back().success = "Location.Response<Integration.Attempt>";
  group.routes.back().errors = {"InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::get, "integration/:integrationID/connect/oauth/:attemptID",
                                          "integration.oauth.status", "Get OAuth attempt status",
                                          "Poll the current status of an OAuth attempt."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}, {"attemptID", "Integration.AttemptID"}};
  group.routes.back().success = "Location.Response<Integration.AttemptStatus>";
  group.routes.back().errors = {"IntegrationNotFoundError", "IntegrationAttemptNotFoundError"};

  group.routes.push_back(integrationRoute(
      Method::post, "integration/:integrationID/connect/oauth/:attemptID/complete", "integration.oauth.complete",
      "Complete OAuth connection",
      "Complete a code-based OAuth attempt and store the resulting credential. For an automatic attempt "
      "with `paste`, `code` is the redirect URL copied from the browser, and the result arrives through the "
      "attempt status."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}, {"attemptID", "Integration.AttemptID"}};
  group.routes.back().requestBody = "{ code?: string }";
  group.routes.back().errors = {"IntegrationNotFoundError", "IntegrationAttemptNotFoundError",
                                "InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::delete_,
                                          "integration/:integrationID/connect/oauth/:attemptID",
                                          "integration.oauth.cancel", "Cancel OAuth connection",
                                          "Cancel an OAuth attempt and release its resources."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}, {"attemptID", "Integration.AttemptID"}};

  group.routes.push_back(integrationRoute(Method::post, "integration/:integrationID/connect/command",
                                          "integration.command.connect", "Begin command connection",
                                          "Start a command authentication attempt."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}};
  group.routes.back().requestBody = "{ methodID: Integration.MethodID, label?: string }";
  group.routes.back().success = "Location.Response<Integration.CommandAttempt>";
  group.routes.back().errors = {"IntegrationNotFoundError", "IntegrationMethodNotFoundError",
                                "InvalidRequestError"};

  group.routes.push_back(integrationRoute(Method::get, "integration/:integrationID/connect/command/:attemptID",
                                          "integration.command.status", "Get command attempt status",
                                          "Poll the current status and output of a command authentication "
                                          "attempt."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}, {"attemptID", "Integration.AttemptID"}};
  group.routes.back().success = "Location.Response<Integration.CommandAttemptStatus>";
  group.routes.back().errors = {"IntegrationNotFoundError", "IntegrationAttemptNotFoundError"};

  group.routes.push_back(integrationRoute(Method::delete_,
                                          "integration/:integrationID/connect/command/:attemptID",
                                          "integration.command.cancel", "Cancel command connection",
                                          "Cancel a command authentication attempt and terminate its process."));
  group.routes.back().params = {{"integrationID", "Integration.ID"}, {"attemptID", "Integration.AttemptID"}};
  return group;
}

}  // namespace lazycode::protocol::groups
