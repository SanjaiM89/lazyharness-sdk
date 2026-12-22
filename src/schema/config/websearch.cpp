#include "schema/config/websearch.hpp"

namespace lazycode::schema {
namespace cfg_websearch = config::websearch;

cfg_websearch::Info Codec<cfg_websearch::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_websearch::Info out;
  out.provider = fields.required<std::string>("provider");
  return out;
}

Json Codec<cfg_websearch::Info>::encode(const cfg_websearch::Info &value) {
  return Json{{"provider", value.provider}};
}

cfg_websearch::Selection Codec<cfg_websearch::Selection>::decode(const Json &value) {
  if (value.is_boolean()) {
    if (value.get<bool>()) detail::mismatch("false or provider settings", value);
    return false;
  }
  return Codec<cfg_websearch::Info>::decode(value);
}

Json Codec<cfg_websearch::Selection>::encode(const cfg_websearch::Selection &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) return Json(item);
        else return encodeValue(item);
      },
      value);
}

}  // namespace lazycode::schema
