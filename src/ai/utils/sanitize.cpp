#include "ai/utils/sanitize.hpp"

#include <string>
#include <utility>

#include "util/js_text.hpp"

namespace lazycode::ai::utils {

namespace {

using Json = lazycode::schema::Json;

}  // namespace

std::string sanitizeSurrogates(std::string value) {
  const std::u16string units = lazycode::util::utf8ToUtf16(value);
  const std::string fixed = lazycode::util::utf16ToUtf8(lazycode::util::toWellFormed(units));
  return fixed == value ? value : fixed;
}

Json sanitizeSurrogates(const Json &value) {
  if (value.is_string()) return sanitizeSurrogates(value.get<std::string>());
  if (value.is_array()) {
    Json out = Json::array();
    bool unchanged = true;
    for (const Json &item : value) {
      Json next = sanitizeSurrogates(item);
      unchanged = unchanged && next == item;
      out.push_back(std::move(next));
    }
    return unchanged ? value : out;
  }
  if (value.is_object()) {
    Json out = Json::object();
    bool unchanged = true;
    for (const auto &[key, item] : value.items()) {
      std::string nextKey = sanitizeSurrogates(key);
      Json next = sanitizeSurrogates(item);
      unchanged = unchanged && nextKey == key && next == item;
      out[nextKey] = std::move(next);
    }
    return unchanged ? value : out;
  }
  return value;
}

}  // namespace lazycode::ai::utils
