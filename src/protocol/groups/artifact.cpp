#include "protocol/groups/artifact.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

namespace {

constexpr std::string_view EXPERIMENTAL =
    "Experimental: needs experimental.artifacts in the Location's config and may change without notice.";

std::vector<std::string> commonErrors() { return {"ForbiddenError", "LocationNotFoundError", "ServiceUnavailableError"}; }

std::vector<std::string> itemErrors() {
  std::vector<std::string> out = {"ArtifactNotFoundError"};
  for (const std::string &error : commonErrors()) out.push_back(error);
  return out;
}

std::string described(const std::string &description) { return description + " " + std::string(EXPERIMENTAL); }

}  // namespace

std::vector<Route> artifactEndpoints() {
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/artifacts/providers",
      .operationId = "experimental.artifacts.providers",
      .summary = "List artifact providers",
      .description = described("Return active artifact providers and default."),
      .tags = {"experimental"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Artifact.Provider>>",
      .errors = commonErrors(),
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/artifacts",
      .operationId = "experimental.artifacts.list",
      .summary = "List artifacts",
      .description = described("List published artifacts, newest update first."),
      .tags = {"experimental"},
      .query = {locationQueryParameter(),
                QueryParameter{"sessionID", "Session.ID", std::nullopt, false, std::nullopt},
                QueryParameter{"provider", "Artifact.ProviderID", std::nullopt, false, std::nullopt}},
      .success = "Location.Response<Array<Artifact.Info>>",
      .errors = [] {
        std::vector<std::string> errors = {"SessionNotFoundError"};
        for (const std::string &error : commonErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/artifacts",
      .operationId = "experimental.artifacts.create",
      .summary = "Create artifact",
      .description = described("Publish a new artifact through the selected or default artifact provider."),
      .tags = {"experimental"},
      .query = {locationQueryParameter()},
      .requestBody = "Artifact.CreateInput",
      .success = "Location.Response<Artifact.Info>",
      .errors = [] {
        std::vector<std::string> errors = {"InvalidRequestError", "ProviderNotFoundError", "SessionNotFoundError"};
        for (const std::string &error : commonErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/artifacts/:artifactID",
      .operationId = "experimental.artifacts.get",
      .summary = "Read artifact",
      .description = described("Read an artifact's metadata and file contents."),
      .tags = {"experimental"},
      .params = {{"artifactID", "Artifact.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Artifact.Content>",
      .errors = [] {
        std::vector<std::string> errors = {"ProviderNotFoundError"};
        for (const std::string &error : itemErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  out.push_back(Route{
      .method = Method::patch,
      .path = "/api/experimental/artifacts/:artifactID",
      .operationId = "experimental.artifacts.update",
      .summary = "Update artifact",
      .description = described("Replace an artifact's files at the same ID and URL."),
      .tags = {"experimental"},
      .params = {{"artifactID", "Artifact.ID"}},
      .query = {locationQueryParameter()},
      .requestBody = "Artifact.UpdateInput",
      .success = "Location.Response<Artifact.Info>",
      .errors = [] {
        std::vector<std::string> errors = {"InvalidRequestError", "ProviderNotFoundError", "SessionNotFoundError"};
        for (const std::string &error : itemErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/artifacts/:artifactID",
      .operationId = "experimental.artifacts.delete",
      .summary = "Delete artifact",
      .description = described("Remove an artifact and its stored files."),
      .tags = {"experimental"},
      .params = {{"artifactID", "Artifact.ID"}},
      .query = {locationQueryParameter()},
      .errors = [] {
        std::vector<std::string> errors = {"ProviderNotFoundError"};
        for (const std::string &error : itemErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/artifacts/:artifactID/view/*",
      .operationId = "experimental.artifacts.view",
      .summary = "View local artifact",
      .description = described("Serve HTML and static files from the local provider."),
      .tags = {"experimental"},
      .params = {{"artifactID", "Artifact.ID"}},
      .query = {locationQueryParameter()},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = [] {
        std::vector<std::string> errors = {"FileNotFoundError", "InvalidRequestError"};
        for (const std::string &error : itemErrors()) errors.push_back(error);
        return errors;
      }(),
  });
  return out;
}

}  // namespace lazycode::protocol::groups
