#include "schema/config/model.hpp"

#include "schema/model.hpp"

namespace lazycode::schema::config::model {

bool isValidShort(std::string_view value) {
  const size_t slash = value.find('/');
  if (slash == std::string_view::npos || slash == 0) return false;
  if (value.find('#') != std::string_view::npos && value.find('#') < slash) return false;
  const size_t hash = value.find('#', slash + 1);
  if (hash == std::string_view::npos) return slash + 1 < value.size();
  if (hash == slash + 1 || hash + 1 >= value.size()) return false;
  return value.find('#', hash + 1) == std::string_view::npos;
}

Selection parseShort(const std::string &input) {
  const auto ref = lazycode::schema::model::parseRef(input);
  return Selection{.providerID = ref.providerID, .model = ref.id, .variant = ref.variant};
}

}  // namespace lazycode::schema::config::model

namespace lazycode::schema {
namespace cfg_model = config::model;

cfg_model::Selection Codec<cfg_model::Selection>::decode(const Json &value) {
  if (value.is_string()) {
    const std::string text = value.get<std::string>();
    if (!cfg_model::isValidShort(text)) detail::mismatch("a model reference", value);
    return cfg_model::parseShort(text);
  }
  ObjectDecoder fields(value);
  cfg_model::Selection out;
  out.providerID = fields.required<std::string>("providerID");
  if (out.providerID.empty() || out.providerID.find('/') != std::string::npos ||
      out.providerID.find('#') != std::string::npos)
    fields.fail("providerID", "expected a provider id");
  out.model = fields.required<std::string>("model");
  if (out.model.find('#') != std::string::npos) fields.fail("model", "expected a model id");
  out.variant = fields.optional<std::string>("variant");
  if (out.variant && out.variant->find('#') != std::string::npos) fields.fail("variant", "expected a variant id");
  return out;
}

Json Codec<cfg_model::Selection>::encode(const cfg_model::Selection &value) {
  Json out = Json::object();
  out["providerID"] = value.providerID;
  out["model"] = value.model;
  put(out, "variant", value.variant);
  return out;
}

}  // namespace lazycode::schema
