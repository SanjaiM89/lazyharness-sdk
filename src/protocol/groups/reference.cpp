#include "protocol/groups/reference.hpp"

#include <string>
#include <variant>

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeReferenceGroup() {
  Group group{"server.reference", "reference", "Location-scoped project references.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/reference",
      .operationId = "reference.list",
      .summary = "List references",
      .description = "List references available in the requested location.",
      .tags = {"reference"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Reference.Info>>",
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::PublicGitSource;
using lazycode::protocol::groups::PublicInfo;
using lazycode::protocol::groups::PublicLocalSource;
using lazycode::protocol::groups::PublicSource;

PublicSource Codec<PublicSource>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "local") {
    return PublicLocalSource{fields.required<std::string>("path")};
  }
  if (type == "git") {
    return PublicGitSource{fields.required<std::string>("repository"),
                           fields.optional<std::string>("branch")};
  }
  fields.fail("type", "unknown reference source");
}

Json Codec<PublicSource>::encode(const PublicSource &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, PublicLocalSource>) {
          return Json{{"type", "local"}, {"path", item.path}};
        } else {
          Json out = Json{{"type", "git"}, {"repository", item.repository}};
          put(out, "branch", item.branch);
          return out;
        }
      },
      value);
}

PublicInfo Codec<PublicInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  PublicInfo out;
  out.name = fields.required<std::string>("name");
  out.path = fields.required<std::string>("path");
  out.description = fields.optional<std::string>("description");
  out.hidden = fields.optional<bool>("hidden");
  out.source = fields.required<PublicSource>("source");
  return out;
}

Json Codec<PublicInfo>::encode(const PublicInfo &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["path"] = value.path;
  put(out, "description", value.description);
  put(out, "hidden", value.hidden);
  out["source"] = encodeValue(value.source);
  return out;
}

}  // namespace lazycode::schema
