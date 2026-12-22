#include "schema/config/plugin.hpp"

namespace lazycode::schema {
namespace cfg_plugin = config::plugin;

cfg_plugin::Plugin Codec<cfg_plugin::Plugin>::decode(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  ObjectDecoder fields(value);
  cfg_plugin::Entry out;
  out.package = fields.required<std::string>("package");
  out.options = fields.optional<std::map<std::string, Json>>("options");
  return out;
}

Json Codec<cfg_plugin::Plugin>::encode(const cfg_plugin::Plugin &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::string>) {
          return Json(item);
        } else {
          Json out = Json::object();
          out["package"] = item.package;
          put(out, "options", item.options);
          return out;
        }
      },
      value);
}

}  // namespace lazycode::schema
