#include "schema/config/watcher.hpp"

namespace lazycode::schema {
namespace cfg_watcher = config::watcher;

cfg_watcher::Info Codec<cfg_watcher::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_watcher::Info out;
  out.ignore = fields.optional<std::vector<std::string>>("ignore");
  return out;
}

Json Codec<cfg_watcher::Info>::encode(const cfg_watcher::Info &value) {
  Json out = Json::object();
  put(out, "ignore", value.ignore);
  return out;
}

}  // namespace lazycode::schema
