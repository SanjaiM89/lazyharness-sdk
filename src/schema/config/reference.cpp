#include "schema/config/reference.hpp"

namespace lazycode::schema {
namespace cfg_reference = config::reference;

cfg_reference::Entry Codec<cfg_reference::Entry>::decode(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  ObjectDecoder fields(value);
  if (fields.has("repository")) {
    cfg_reference::Git out;
    out.repository = fields.required<std::string>("repository");
    out.branch = fields.optional<std::string>("branch");
    out.description = fields.optional<std::string>("description");
    out.hidden = fields.optional<bool>("hidden");
    return out;
  }
  cfg_reference::Local out;
  out.path = fields.required<std::string>("path");
  out.description = fields.optional<std::string>("description");
  out.hidden = fields.optional<bool>("hidden");
  return out;
}

Json Codec<cfg_reference::Entry>::encode(const cfg_reference::Entry &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::string>) {
          return Json(item);
        } else {
          Json out = Json::object();
          if constexpr (std::is_same_v<T, cfg_reference::Git>) out["repository"] = item.repository;
          if constexpr (std::is_same_v<T, cfg_reference::Git>) put(out, "branch", item.branch);
          if constexpr (std::is_same_v<T, cfg_reference::Local>) out["path"] = item.path;
          put(out, "description", item.description);
          put(out, "hidden", item.hidden);
          return out;
        }
      },
      value);
}

}  // namespace lazycode::schema
