#include "protocol/groups/vcs.hpp"

#include <string>

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeVcsGroup() {
  Group group{"server.vcs", "vcs", "Location-scoped version control routes.", {}};
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/vcs/init",
      .operationId = "vcs.init",
      .summary = "Initialize VCS repository",
      .description = "Initialize a repository using the selected VCS provider in a markerless project's "
                     "directory and refresh its location services. Omitting provider defaults to git; built-in "
                     "git and hg providers support initialization. An unknown provider returns 400; a "
                     "registered provider without init returns 501.",
      .tags = {"vcs"},
      .query = {locationQueryParameter(),
                QueryParameter{"provider", "string", std::nullopt, false,
                               "VCS provider to initialize. Defaults to git."}},
      .errors = {"ConflictError", "InvalidRequestError", "VcsInitNotSupportedError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/vcs",
      .operationId = "vcs.get",
      .summary = "VCS info",
      .description = "Get current and default branch information for the requested location.",
      .tags = {"vcs"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Vcs.Info>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/vcs/base",
      .operationId = "vcs.base",
      .summary = "VCS review base",
      .description = "Infer a local review base from named branch creation history, or the repository default "
                     "only when currently on that branch. Returns null before the first commit or when the "
                     "provider lacks base metadata; ambiguous Git history requires an explicit base on diff "
                     "requests.",
      .tags = {"vcs"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Vcs.Base | null>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/vcs/status",
      .operationId = "vcs.status",
      .summary = "VCS status",
      .description = "List uncommitted working-copy changes relative to the requested location.",
      .tags = {"vcs"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Vcs.FileStatus>>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/vcs/branch",
      .operationId = "vcs.branch.list",
      .summary = "VCS branches",
      .description = "List local and remote branches available at the requested location.",
      .tags = {"vcs"},
      .query = {locationQueryParameter(), QueryParameter{"search", "string", std::nullopt, false, std::nullopt},
                QueryParameter{"limit", "PositiveInt", std::nullopt, false, std::nullopt}},
      .success = "Location.Response<Vcs.BranchList>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/vcs/diff",
      .operationId = "vcs.diff",
      .summary = "VCS diff",
      .description = "Diff HEAD to the working copy (working), the base merge-base to the working copy "
                     "(branch), or the base merge-base to HEAD (committed). Omitting base preserves "
                     "repository-default comparison; supplying it overrides the comparison without saving it.",
      .tags = {"vcs"},
      .query = {locationQueryParameter(),
                QueryParameter{"mode", "Vcs.Mode", std::nullopt, false, std::nullopt},
                QueryParameter{"base", "string", std::nullopt, false, std::nullopt},
                QueryParameter{"context", "NonNegativeInt", std::nullopt, false, std::nullopt},
                QueryParameter{"untracked", "Vcs.Untracked", std::nullopt, false, std::nullopt}},
      .success = "Location.Response<Array<FileDiff.Info>>",
      .errors = {"ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::VcsInitNotSupportedError;

VcsInitNotSupportedError Codec<VcsInitNotSupportedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("_tag");
  if (type != "VcsInitNotSupportedError") fields.fail("_tag", "expected VcsInitNotSupportedError");
  return VcsInitNotSupportedError{fields.required<std::string>("providerID"),
                                 fields.required<std::string>("message")};
}

Json Codec<VcsInitNotSupportedError>::encode(const VcsInitNotSupportedError &value) {
  return Json{{"_tag", "VcsInitNotSupportedError"}, {"providerID", value.providerID}, {"message", value.message}};
}

}  // namespace lazycode::schema
