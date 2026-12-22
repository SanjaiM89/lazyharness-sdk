#include "schema/permission_saved.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::permission_saved {

bool isValidID(std::string_view value) { return !value.empty(); }

ID createID() { return "psv_" + identifier::ascending(); }

}  // namespace lazycode::schema::permission_saved

namespace lazycode::schema {

permission_saved::Info Codec<permission_saved::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  permission_saved::Info out;
  out.id = fields.required<std::string>("id");
  out.projectID = fields.required<std::string>("projectID");
  out.action = fields.required<std::string>("action");
  out.resource = fields.required<std::string>("resource");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  out.time.updated = timeFields.required<double>("updated");
  return out;
}

Json Codec<permission_saved::Info>::encode(const permission_saved::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["projectID"] = value.projectID;
  out["action"] = value.action;
  out["resource"] = value.resource;
  out["time"] = Json{{"created", value.time.created}, {"updated", value.time.updated}};
  return out;
}

}  // namespace lazycode::schema
