#include "protocol/groups/location.hpp"

#include <map>
#include <optional>
#include <string>

namespace lazycode::protocol::groups {

LocationQuery locationQueryFrom(const std::map<std::string, std::string> &query) {
  LocationQuery out;
  const auto found = query.find("location[directory]");
  if (found != query.end()) out.location = LocationQuery::Location{found->second};
  return out;
}

QueryParameter locationQueryParameter() {
  return QueryParameter{"location", "LocationQuery", "deepObject", true,
                        "Location to run the request in, sent as location[directory]. Omit to use the server's "
                        "default location."};
}

Route scratchEndpoint() {
  return Route{
      .method = Method::post,
      .path = "/api/experimental/location/scratch",
      .operationId = "experimental.location.scratch",
      .summary = "Create a scratch location",
      .description = "Experimental: may change without compatibility guarantees. Create a persistent working "
                     "directory for a session without a project.",
      .tags = {"experimental"},
      .success = "Location.PublicRef",
      .errors = {"ForbiddenError", "LocationNotFoundError", "ServiceUnavailableError"},
  };
}

Group makeLocationGroup() {
  Group group{"server.location", "location", "", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/location",
      .operationId = "location.get",
      .summary = "Get location",
      .description = "Resolve the requested location or the server default location.",
      .tags = {"location"},
      .query = {locationQueryParameter()},
      .success = "Location.PublicInfo",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/location/reload",
      .operationId = "location.reload",
      .summary = "Reload configuration",
      .description = "Shut down and rebuild every loaded location. Pending permissions and forms are cancelled; "
                     "running sessions continue with fresh services at the next step boundary. Emits "
                     "location.shutdown for client recovery and responds once all replacement builds settle.",
      .tags = {"location"},
      .errors = {"ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::LocationQuery;

LocationQuery::Location Codec<LocationQuery::Location>::decode(const Json &value) {
  ObjectDecoder fields(value);
  LocationQuery::Location out;
  out.directory = fields.optional<std::string>("directory");
  return out;
}

Json Codec<LocationQuery::Location>::encode(const LocationQuery::Location &value) {
  Json out = Json::object();
  put(out, "directory", value.directory);
  return out;
}

LocationQuery Codec<LocationQuery>::decode(const Json &value) {
  ObjectDecoder fields(value);
  LocationQuery out;
  if (const auto location = fields.nullable<LocationQuery::Location>("location")) out.location = *location;
  return out;
}

Json Codec<LocationQuery>::encode(const LocationQuery &value) {
  Json out = Json::object();
  if (value.location) {
    Json location = Json::object();
    put(location, "directory", value.location->directory);
    out["location"] = std::move(location);
  }
  return out;
}

}  // namespace lazycode::schema
