#include "schema/config/formatter.hpp"

namespace lazycode::schema {
namespace cfg_formatter = config::formatter;

cfg_formatter::Entry Codec<cfg_formatter::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_formatter::Entry out;
  out.disabled = fields.optional<bool>("disabled");
  out.command = fields.optional<std::vector<std::string>>("command");
  out.environment = fields.optional<std::map<std::string, std::string>>("environment");
  out.extensions = fields.optional<std::vector<std::string>>("extensions");
  return out;
}

Json Codec<cfg_formatter::Entry>::encode(const cfg_formatter::Entry &value) {
  Json out = Json::object();
  put(out, "disabled", value.disabled);
  put(out, "command", value.command);
  put(out, "environment", value.environment);
  put(out, "extensions", value.extensions);
  return out;
}

cfg_formatter::Info Codec<cfg_formatter::Info>::decode(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  std::map<std::string, cfg_formatter::Entry> entries;
  for (const auto &[name, item] : value.items()) entries.emplace(name, decodeValue<cfg_formatter::Entry>(item));
  return entries;
}

Json Codec<cfg_formatter::Info>::encode(const cfg_formatter::Info &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) return Json(item);
        else return encodeValue(item);
      },
      value);
}

}  // namespace lazycode::schema
