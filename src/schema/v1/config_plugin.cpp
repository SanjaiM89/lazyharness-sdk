#include "schema/v1/config_plugin.hpp"

namespace lazycode::schema {
namespace cplv1 = config_plugin_v1;

cplv1::Spec Codec<cplv1::Spec>::decode(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  if (!value.is_array() || value.size() != 2) {
    throw DecodeFailure{DecodeError{{Issue{"", "expected a string or a two-item tuple"}}}};
  }
  if (!value[0].is_string()) {
    throw DecodeFailure{DecodeError{{Issue{"0", "expected a string"}}}};
  }
  if (!value[1].is_object()) {
    throw DecodeFailure{DecodeError{{Issue{"1", "expected an object"}}}};
  }
  cplv1::Options options;
  for (const auto &[key, item] : value[1].items()) options.emplace(key, item);
  return std::make_pair(value[0].get<std::string>(), std::move(options));
}

Json Codec<cplv1::Spec>::encode(const cplv1::Spec &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::string>) {
          return item;
        } else {
          Json options = Json::object();
          for (const auto &[key, option] : item.second) options[key] = option;
          return Json::array({item.first, options});
        }
      },
      value);
}

}  // namespace lazycode::schema
