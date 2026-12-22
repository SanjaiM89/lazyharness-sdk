#include "schema/config/lsp.hpp"

namespace lazycode::schema {
namespace cfg_lsp = config::lsp;

cfg_lsp::Entry Codec<cfg_lsp::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.has("disabled") && fields.required<bool>("disabled")) return cfg_lsp::Disabled{};
  cfg_lsp::Server out;
  out.command = fields.required<std::vector<std::string>>("command");
  out.extensions = fields.optional<std::vector<std::string>>("extensions");
  out.disabled = fields.optional<bool>("disabled");
  out.env = fields.optional<std::map<std::string, std::string>>("env");
  out.initialization = fields.optional<std::map<std::string, Json>>("initialization");
  return out;
}

Json Codec<cfg_lsp::Entry>::encode(const cfg_lsp::Entry &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, cfg_lsp::Disabled>) {
          out["disabled"] = true;
        } else {
          out["command"] = item.command;
          put(out, "extensions", item.extensions);
          put(out, "disabled", item.disabled);
          put(out, "env", item.env);
          put(out, "initialization", item.initialization);
        }
        return out;
      },
      value);
}

cfg_lsp::Info Codec<cfg_lsp::Info>::decode(const Json &value) {
  if (value.is_boolean()) return value.get<bool>();
  std::map<std::string, cfg_lsp::Entry> servers;
  for (const auto &[name, item] : value.items()) servers.emplace(name, decodeValue<cfg_lsp::Entry>(item));
  return servers;
}

Json Codec<cfg_lsp::Info>::encode(const cfg_lsp::Info &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) return Json(item);
        else return encodeValue(item);
      },
      value);
}

}  // namespace lazycode::schema
