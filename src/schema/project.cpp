#include "schema/project.hpp"

namespace lazycode::schema::project {

bool isValidVcs(std::string_view value) {
  if (value.empty()) return false;
  const char first = value.front();
  if (first < 'a' || first > 'z') return false;
  for (const char letter : value) {
    const bool ok = (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '.' ||
                    letter == '_' || letter == '-';
    if (!ok) return false;
  }
  return true;
}

namespace events {

using event::field;

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "project.updated",
      .schema = {field<std::string>("id"), field<std::string>("canonical"), event::optionalField<std::string>("vcs"),
                 event::optionalField<std::string>("name"), event::optionalField<Icon>("icon"),
                 event::optionalField<Commands>("commands"), field<Time>("time"),
                 field<std::vector<std::string>>("sandboxes")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::project

namespace lazycode::schema {
namespace proj = project;

proj::Icon Codec<proj::Icon>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::Icon out;
  out.url = fields.optional<std::string>("url");
  out.override_ = fields.optional<std::string>("override");
  out.color = fields.optional<std::string>("color");
  return out;
}

Json Codec<proj::Icon>::encode(const proj::Icon &value) {
  Json out = Json::object();
  put(out, "url", value.url);
  put(out, "override", value.override_);
  put(out, "color", value.color);
  return out;
}

proj::Commands Codec<proj::Commands>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::Commands out;
  out.start = fields.optional<std::string>("start");
  return out;
}

Json Codec<proj::Commands>::encode(const proj::Commands &value) {
  Json out = Json::object();
  put(out, "start", value.start);
  return out;
}

proj::Time Codec<proj::Time>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::Time out;
  out.created = fields.required<int64_t>("created");
  if (out.created < 0) fields.fail("created", "expected a non-negative integer");
  out.updated = fields.required<int64_t>("updated");
  if (out.updated < 0) fields.fail("updated", "expected a non-negative integer");
  out.active = fields.required<int64_t>("active");
  if (out.active < 0) fields.fail("active", "expected a non-negative integer");
  out.archived = fields.optional<int64_t>("archived");
  if (out.archived && *out.archived < 0) fields.fail("archived", "expected a non-negative integer");
  return out;
}

Json Codec<proj::Time>::encode(const proj::Time &value) {
  Json out = Json::object();
  out["created"] = value.created;
  out["updated"] = value.updated;
  out["active"] = value.active;
  put(out, "archived", value.archived);
  return out;
}

proj::Info Codec<proj::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::Info out;
  out.id = fields.required<std::string>("id");
  out.canonical = fields.required<std::string>("canonical");
  out.vcs = fields.optional<std::string>("vcs");
  if (out.vcs && !proj::isValidVcs(*out.vcs)) fields.fail("vcs", "expected a vcs name");
  out.name = fields.optional<std::string>("name");
  out.icon = fields.optional<proj::Icon>("icon");
  out.commands = fields.optional<proj::Commands>("commands");
  out.time = fields.required<proj::Time>("time");
  out.sandboxes = fields.required<std::vector<std::string>>("sandboxes");
  return out;
}

Json Codec<proj::Info>::encode(const proj::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["canonical"] = value.canonical;
  put(out, "vcs", value.vcs);
  put(out, "name", value.name);
  put(out, "icon", value.icon);
  put(out, "commands", value.commands);
  out["time"] = encodeValue(value.time);
  out["sandboxes"] = value.sandboxes;
  return out;
}

proj::UpdateInput Codec<proj::UpdateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::UpdateInput out;
  out.projectID = fields.required<std::string>("projectID");
  out.canonical = fields.optional<std::string>("canonical");
  out.name = fields.optional<std::string>("name");
  out.icon = fields.optional<proj::Icon>("icon");
  out.commands = fields.optional<proj::Commands>("commands");
  return out;
}

Json Codec<proj::UpdateInput>::encode(const proj::UpdateInput &value) {
  Json out = Json::object();
  out["projectID"] = value.projectID;
  put(out, "canonical", value.canonical);
  put(out, "name", value.name);
  put(out, "icon", value.icon);
  put(out, "commands", value.commands);
  return out;
}

proj::Vcs Codec<proj::Vcs>::decode(const Json &value) {
  ObjectDecoder fields(value);
  proj::Vcs out;
  out.type = fields.required<std::string>("type");
  if (!proj::isValidVcs(out.type)) fields.fail("type", "expected a vcs name");
  out.store = fields.required<std::string>("store");
  return out;
}

Json Codec<proj::Vcs>::encode(const proj::Vcs &value) {
  Json out = Json::object();
  out["type"] = value.type;
  out["store"] = value.store;
  return out;
}

}  // namespace lazycode::schema
