#include "schema/config/agent.hpp"

namespace lazycode::schema::config::agent {

bool isValidColor(std::string_view value) {
  if (value.size() != 7 || value[0] != '#') return false;
  for (size_t index = 1; index < value.size(); index++) {
    const char letter = value[index];
    const bool hex = (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f') ||
                     (letter >= 'A' && letter <= 'F');
    if (!hex) return false;
  }
  return true;
}

}  // namespace lazycode::schema::config::agent

namespace lazycode::schema {
namespace cfg_agent = config::agent;

cfg_agent::Info Codec<cfg_agent::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_agent::Info out;
  out.model = fields.optional<config::model::Selection>("model");
  out.request = fields.optional<config::provider::Request>("request");
  out.system = fields.optional<std::string>("system");
  out.description = fields.optional<std::string>("description");
  out.mode = fields.optional<agent::Mode>("mode");
  out.hidden = fields.optional<bool>("hidden");
  const auto color = fields.optional<std::string>("color");
  if (color && cfg_agent::isValidColor(*color)) out.color = color;
  out.steps = fields.optional<int64_t>("steps");
  if (out.steps && *out.steps <= 0) fields.fail("steps", "expected a positive integer");
  out.disabled = fields.optional<bool>("disabled");
  out.permissions = fields.optional<permission::Ruleset>("permissions");
  return out;
}

Json Codec<cfg_agent::Info>::encode(const cfg_agent::Info &value) {
  Json out = Json::object();
  put(out, "model", value.model);
  put(out, "request", value.request);
  put(out, "system", value.system);
  put(out, "description", value.description);
  put(out, "mode", value.mode);
  put(out, "hidden", value.hidden);
  put(out, "color", value.color);
  put(out, "steps", value.steps);
  put(out, "disabled", value.disabled);
  put(out, "permissions", value.permissions);
  return out;
}

}  // namespace lazycode::schema
