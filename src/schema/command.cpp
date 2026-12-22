#include "schema/command.hpp"

namespace lazycode::schema::command {

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "command.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::command

namespace lazycode::schema {

command::Info Codec<command::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  command::Info out;
  out.name = fields.required<std::string>("name");
  out.description = fields.optional<std::string>("description");
  return out;
}

Json Codec<command::Info>::encode(const command::Info &value) {
  Json out = Json::object();
  out["name"] = value.name;
  put(out, "description", value.description);
  return out;
}

}  // namespace lazycode::schema
