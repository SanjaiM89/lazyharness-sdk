#include "util/codemode_fetch.hpp"

#include <cctype>

namespace lazycode::util::codemode_fetch {
namespace {

std::string upper(std::string value) {
  for (char &ch : value) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return value;
}

std::string jsString(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_null()) return "null";
  if (value.is_boolean()) return value.get<bool>() ? "true" : "false";
  if (value.is_number_integer()) return std::to_string(value.get<long long>());
  if (value.is_number_unsigned()) return std::to_string(value.get<unsigned long long>());
  if (value.is_number_float()) return value.dump();
  if (value.is_array()) return value.dump();
  if (value.is_object()) return "[object Object]";
  return value.dump();
}

}  // namespace

bool idempotent(const Json &init) {
  if (!init.is_object()) return true;
  const auto method = init.find("method");
  if (method == init.end()) return true;
  if (!method->is_string()) return false;
  const std::string value = upper(method->get<std::string>());
  return value == "GET" || value == "HEAD";
}

Display display(const Json &input, const Json &init) {
  std::string method = "GET";
  if (init.is_object()) {
    const auto field = init.find("method");
    if (field != init.end()) method = upper(jsString(*field));
  }
  return Display{method, jsString(input)};
}

}  // namespace lazycode::util::codemode_fetch
