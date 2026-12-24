#include "util/canonical_json.hpp"

#include <cmath>

namespace lazycode::util {

namespace {

using Json = lazycode::schema::Json;

void write(std::string &out, const Json &value) {
  if (value.is_array()) {
    out.push_back('[');
    bool first = true;
    for (const auto &item : value) {
      if (!first) out.push_back(',');
      first = false;
      write(out, item);
    }
    out.push_back(']');
    return;
  }
  if (value.is_object()) {
    out.push_back('{');
    bool first = true;
    // nlohmann's default object is a sorted map, matching the JS key sort for
    // ASCII keys.
    for (auto it = value.begin(); it != value.end(); ++it) {
      if (!first) out.push_back(',');
      first = false;
      out += Json(it.key()).dump();
      out.push_back(':');
      write(out, it.value());
    }
    out.push_back('}');
    return;
  }
  if (value.is_number_float()) {
    const double number = value.get<double>();
    if (std::isfinite(number) && std::floor(number) == number && std::abs(number) < 1e21) {
      out += Json(static_cast<long long>(number)).dump();
      return;
    }
  }
  out += value.dump();
}

}  // namespace

std::string canonicalJson(const lazycode::schema::Json &value) {
  std::string out;
  write(out, value);
  return out;
}

}  // namespace lazycode::util
