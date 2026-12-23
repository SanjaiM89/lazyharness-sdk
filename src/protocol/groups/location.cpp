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
  return Route{Method::post,
               "/api/experimental/location/scratch",
               "experimental.location.scratch",
               "Create a scratch location",
               "Experimental: may change without compatibility guarantees. Create a persistent working "
               "directory for a session without a project.",
               {"experimental"},
               {},
               std::nullopt,
               "Location.PublicRef",
               {"ForbiddenError", "LocationNotFoundError", "ServiceUnavailableError"}};
}

Group makeLocationGroup() {
  Group group{"server.location", "location", "", {}};
  group.routes.push_back(Route{
      Method::get,
      "/api/location",
      "location.get",
      "Get location",
      "Resolve the requested location or the server default location.",
      {"location"},
      {locationQueryParameter()},
      std::nullopt,
      "Location.PublicInfo",
      {}});
  group.routes.push_back(Route{
      Method::post,
      "/api/location/reload",
      "location.reload",
      "Reload configuration",
      "Shut down and rebuild every loaded location. Pending permissions and forms are cancelled; running "
      "sessions continue with fresh services at the next step boundary. Emits location.shutdown for client "
      "recovery and responds once all replacement builds settle.",
      {"location"},
      {},
      std::nullopt,
      std::nullopt,
      {"ServiceUnavailableError"}});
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
