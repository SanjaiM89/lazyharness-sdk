#include "schema/agent.hpp"

namespace lazycode::schema::agent {

std::string_view toString(Mode value) {
  switch (value) {
    case Mode::subagent: return "subagent";
    case Mode::primary: return "primary";
    case Mode::all: return "all";
  }
  return "primary";
}

std::optional<Mode> modeFromString(std::string_view value) {
  if (value == "subagent") return Mode::subagent;
  if (value == "primary") return Mode::primary;
  if (value == "all") return Mode::all;
  return std::nullopt;
}

Info defaultInfo(const ID &id) {
  return Info{
      .id = id,
      .name = id,
      .request = provider::Request{},
      .mode = Mode::primary,
      .hidden = false,
      .permissions =
          {
              permission::Rule{"*", "*", permission::Effect::allow},
              permission::Rule{"read", "*.env", permission::Effect::ask},
              permission::Rule{"read", "*.env.*", permission::Effect::ask},
              permission::Rule{"read", "*.env.example", permission::Effect::allow},
          },
  };
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "agent.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::agent

namespace lazycode::schema {
namespace ag = agent;

ag::Mode Codec<ag::Mode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = ag::modeFromString(text);
  if (!parsed) detail::mismatch("an agent mode", value);
  return *parsed;
}

Json Codec<ag::Mode>::encode(ag::Mode value) { return std::string(ag::toString(value)); }

ag::Instructions Codec<ag::Instructions>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ag::Instructions out;
  out.selected = fields.required<std::string>("selected");
  out.unselected = fields.required<std::string>("unselected");
  return out;
}

Json Codec<ag::Instructions>::encode(const ag::Instructions &value) {
  Json out = Json::object();
  out["selected"] = value.selected;
  out["unselected"] = value.unselected;
  return out;
}

ag::Info Codec<ag::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ag::Info out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.model = fields.optional<model::Ref>("model");
  out.request = fields.required<provider::Request>("request");
  out.system = fields.optional<std::string>("system");
  out.instructions = fields.optional<ag::InstructionText>("instructions");
  out.description = fields.optional<std::string>("description");
  out.mode = fields.required<ag::Mode>("mode");
  out.hidden = fields.required<bool>("hidden");
  out.color = fields.optional<std::string>("color");
  out.steps = fields.optional<int64_t>("steps");
  if (out.steps && *out.steps <= 0) fields.fail("steps", "expected a positive integer");
  out.permissions = fields.required<permission::Ruleset>("permissions");
  return out;
}

Json Codec<ag::Info>::encode(const ag::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  put(out, "model", value.model);
  out["request"] = encodeValue(value.request);
  put(out, "system", value.system);
  put(out, "instructions", value.instructions);
  put(out, "description", value.description);
  out["mode"] = ag::toString(value.mode);
  out["hidden"] = value.hidden;
  put(out, "color", value.color);
  put(out, "steps", value.steps);
  out["permissions"] = encodeValue(value.permissions);
  return out;
}

}  // namespace lazycode::schema
