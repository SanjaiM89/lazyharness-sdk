#include "schema/v1/config_command.hpp"

namespace lazycode::schema {
namespace ccv1 = config_command_v1;

ccv1::Info Codec<ccv1::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ccv1::Info out;
  out.template_ = fields.required<std::string>("template");
  out.description = fields.optional<std::string>("description");
  out.agent = fields.optional<std::string>("agent");
  out.model = fields.optional<std::string>("model");
  out.variant = fields.optional<std::string>("variant");
  out.subtask = fields.optional<bool>("subtask");
  return out;
}

Json Codec<ccv1::Info>::encode(const ccv1::Info &value) {
  Json out = Json::object();
  out["template"] = value.template_;
  put(out, "description", value.description);
  put(out, "agent", value.agent);
  put(out, "model", value.model);
  put(out, "variant", value.variant);
  put(out, "subtask", value.subtask);
  return out;
}

}  // namespace lazycode::schema
