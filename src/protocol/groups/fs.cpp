#include "protocol/groups/fs.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeFileSystemGroup() {
  Group group{"server.fs", "filesystem", "Experimental location-scoped filesystem routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/fs/read/*",
      .operationId = "fs.read",
      .summary = "Read file",
      .description = "Stream one file relative to the requested location with ETag, Last-Modified, and "
                     "single-range HTTP Range support (206 Partial Content, 416 Range Not Satisfiable, and "
                     "304 Not Modified; multi-range and malformed Range headers fall back to 200).",
      .tags = {"filesystem"},
      .query = {locationQueryParameter()},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = {"FileNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/fs/list",
      .operationId = "fs.list",
      .summary = "List directory",
      .description = "List direct children using an absolute path or a path relative to the requested "
                     "location, including parents and siblings outside its directory. Entry paths remain "
                     "relative to the requested location; listing does not switch locations.",
      .tags = {"filesystem"},
      .query = {locationQueryParameter(),
                QueryParameter{"path", "string", std::nullopt, false,
                               "An absolute path or a path relative to the requested location. Defaults to the "
                               "location directory."}},
      .success = "Location.Response<Array<FileSystem.Entry>>",
      .errors = {"FileNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/fs/find",
      .operationId = "fs.find",
      .summary = "Find files",
      .description = "Find recursively ranked filesystem entries relative to the requested location.",
      .tags = {"filesystem"},
      .query = {locationQueryParameter(),
                QueryParameter{"query", "string", std::nullopt, false, std::nullopt},
                QueryParameter{"type", "FileSystem.FindInput.type", std::nullopt, false, std::nullopt},
                QueryParameter{"limit", "PositiveInt", std::nullopt, false, std::nullopt}},
      .success = "Location.Response<Array<FileSystem.Entry>>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/fs/write",
      .operationId = "experimental.fs.write",
      .summary = "Write file",
      .description = "Write the raw request body to an absolute path or a path relative to the requested "
                     "location, creating parent directories, and return the resolved absolute path. Unlike "
                     "read, the target is not confined to the location. Experimental: may change without "
                     "compatibility guarantees.",
      .tags = {"filesystem"},
      .query = {locationQueryParameter(),
                QueryParameter{"path", "string", std::nullopt, false,
                               "An absolute path or a path relative to the requested location. Missing parent "
                               "directories are created."}},
      .requestBody = "Uint8Array",
      .success = "Location.Response<FileSystem.Write>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/fs/watch",
      .operationId = "experimental.fs.watch",
      .summary = "Watch file",
      .description = "Watch one file relative to the requested location for 24 hours, publishing "
                     "filesystem.changed on that location when it changes. Watching an already watched file "
                     "resets its expiry. Paths follow read confinement. Experimental: may change without "
                     "compatibility guarantees.",
      .tags = {"filesystem"},
      .query = {locationQueryParameter()},
      .requestBody = "{ path: string }",
      .errors = {"FileNotFoundError", "ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/fs/watch",
      .operationId = "experimental.fs.unwatch",
      .summary = "Unwatch file",
      .description = "Stop watching one file relative to the requested location. Experimental: may change "
                     "without compatibility guarantees.",
      .tags = {"filesystem"},
      .query = {locationQueryParameter()},
      .requestBody = "{ path: string }",
  });
  return group;
}

}  // namespace lazycode::protocol::groups
