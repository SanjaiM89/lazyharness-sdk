#include "schema/config/command.hpp"

namespace lazycode::schema {
namespace cfg_command = config::command;

cfg_command::Info Codec<cfg_command::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_command::Info out;
  out.template_ = fields.required<std::string>("template");
  out.description = fields.optional<std::string>("description");
  out.agent = fields.optional<std::string>("agent");
  out.model = fields.optional<config::model::Selection>("model");
  out.subagent = fields.optional<bool>("subagent");
  out.subtask = fields.optional<bool>("subtask");
  return out;
}

Json Codec<cfg_command::Info>::encode(const cfg_command::Info &value) {
  Json out = Json::object();
  out["template"] = value.template_;
  put(out, "description", value.description);
  put(out, "agent", value.agent);
  put(out, "model", value.model);
  put(out, "subagent", value.subagent);
  put(out, "subtask", value.subtask);
  return out;
}

}  // namespace lazycode::schema
