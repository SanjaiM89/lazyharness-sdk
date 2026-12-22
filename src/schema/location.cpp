#include "schema/location.hpp"

#include "schema/workspace_id.hpp"

namespace lazycode::schema::location {

PublicRef publicRef(const Ref &ref) { return PublicRef{ref.directory}; }

PublicInfo publicInfo(const Info &info) { return PublicInfo{info.directory, info.project}; }

Ref refFromInfo(const Info &info) { return Ref{info.directory, info.workspaceID}; }

}  // namespace lazycode::schema::location

namespace lazycode::schema {
namespace loc = location;

namespace {

std::optional<std::string> workspaceID(ObjectDecoder &fields) {
  auto value = fields.optional<std::string>("workspaceID");
  if (value && !workspace_id::isValid(*value)) fields.fail("workspaceID", "invalid workspace ID");
  return value;
}

}  // namespace

loc::Ref Codec<loc::Ref>::decode(const Json &value) {
  ObjectDecoder fields(value);
  loc::Ref ref;
  ref.directory = fields.required<std::string>("directory");
  ref.workspaceID = workspaceID(fields);
  return ref;
}

Json Codec<loc::Ref>::encode(const loc::Ref &value) {
  Json out = Json::object();
  put(out, "directory", value.directory);
  put(out, "workspaceID", value.workspaceID);
  return out;
}

loc::PublicRef Codec<loc::PublicRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return loc::PublicRef{fields.required<std::string>("directory")};
}

Json Codec<loc::PublicRef>::encode(const loc::PublicRef &value) {
  Json out = Json::object();
  put(out, "directory", value.directory);
  return out;
}

loc::ProjectRef Codec<loc::ProjectRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return loc::ProjectRef{
      fields.required<std::string>("id"),
      fields.required<std::string>("directory"),
      fields.required<std::string>("canonical"),
  };
}

Json Codec<loc::ProjectRef>::encode(const loc::ProjectRef &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "directory", value.directory);
  put(out, "canonical", value.canonical);
  return out;
}

loc::Info Codec<loc::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  loc::Info info;
  info.directory = fields.required<std::string>("directory");
  info.workspaceID = workspaceID(fields);
  info.project = fields.required<loc::ProjectRef>("project");
  return info;
}

Json Codec<loc::Info>::encode(const loc::Info &value) {
  Json out = Json::object();
  put(out, "directory", value.directory);
  put(out, "workspaceID", value.workspaceID);
  put(out, "project", value.project);
  return out;
}

loc::PublicInfo Codec<loc::PublicInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  loc::PublicInfo info;
  info.directory = fields.required<std::string>("directory");
  info.project = fields.required<loc::ProjectRef>("project");
  return info;
}

Json Codec<loc::PublicInfo>::encode(const loc::PublicInfo &value) {
  Json out = Json::object();
  put(out, "directory", value.directory);
  put(out, "project", value.project);
  return out;
}

}  // namespace lazycode::schema
