#include "schema/plugin_permission.hpp"

namespace lazycode::schema {

using plugin_permission::AssertInput;

AssertInput Codec<AssertInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  AssertInput out;
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.agent = fields.optional<std::string>("agent");
  out.action = fields.required<std::string>("action");
  out.resources = fields.required<std::vector<std::string>>("resources");
  out.save = fields.optional<std::vector<std::string>>("save");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  out.source = fields.optional<permission::Source>("source");
  return out;
}

Json Codec<AssertInput>::encode(const AssertInput &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  put(out, "agent", value.agent);
  out["action"] = value.action;
  out["resources"] = value.resources;
  put(out, "save", value.save);
  put(out, "metadata", value.metadata);
  put(out, "source", value.source);
  return out;
}

}  // namespace lazycode::schema
