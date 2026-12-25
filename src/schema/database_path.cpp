#include "schema/database_path.hpp"

#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "schema/codec.hpp"

namespace lazycode::schema::database_path {

namespace {

bool asciiLetter(char value) {
  const unsigned char byte = static_cast<unsigned char>(value);
  return std::isalpha(byte) != 0;
}

std::string replaceAll(std::string_view input, char from, char to) {
  std::string out(input);
  for (char &value : out) {
    if (value == from) value = to;
  }
  return out;
}

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

}  // namespace

std::string storagePath(std::string_view input, bool windows) {
  if (!windows) return std::string(input);
  return replaceAll(input, '\\', '/');
}

bool isWindowsStoragePath(std::string_view input) {
  if (input.size() >= 3 && asciiLetter(input[0]) && input[1] == ':' && input[2] == '/') return true;
  return input.size() >= 2 && input[0] == '/' && input[1] == '/';
}

std::optional<std::string> storedAbsolutePath(std::string_view input, bool windows) {
  std::string result = storagePath(input, windows);
  // Persisted projects and sessions can move between operating systems during migration.
  if (!result.empty() && result.front() == '/') return result;
  if (isWindowsStoragePath(result)) return result;
  return std::nullopt;
}

std::string absolute(std::string_view input, bool windows) {
  auto result = storedAbsolutePath(input, windows);
  if (!result) throw std::runtime_error("Path is not absolute: " + std::string(input));
  return *result;
}

std::string toPlatform(std::string_view input, bool windows) {
  if (!windows || !isWindowsStoragePath(input)) return std::string(input);
  return replaceAll(input, '/', '\\');
}

std::string absoluteToDriver(std::string_view input, bool windows) { return absolute(input, windows); }

std::string absoluteFromDriver(std::string_view input, bool windows) {
  return toPlatform(absolute(input, windows), windows);
}

std::string directoryToDriver(std::string_view input, bool windows) {
  return input.empty() ? std::string(input) : absolute(input, windows);
}

std::string directoryFromDriver(std::string_view input, bool windows) {
  return input.empty() ? std::string(input) : toPlatform(absolute(input, windows), windows);
}

std::string pathToDriver(std::string_view input, bool windows) { return storagePath(input, windows); }

std::string pathFromDriver(std::string_view input, bool windows) { return storagePath(input, windows); }

std::string absoluteArrayToDriver(const std::vector<std::string> &input, bool windows) {
  Json paths = Json::array();
  for (const std::string &item : input) paths.push_back(absolute(item, windows));
  return paths.dump();
}

std::vector<std::string> absoluteArrayFromDriver(std::string_view input, bool windows) {
  const Json parsed = Json::parse(input.begin(), input.end(), nullptr, false);
  if (parsed.is_discarded()) fail("", "expected JSON array of strings");
  if (!parsed.is_array()) fail("", "expected array");
  std::vector<std::string> out;
  out.reserve(parsed.size());
  for (size_t index = 0; index < parsed.size(); ++index) {
    if (!parsed[index].is_string()) {
      fail(std::to_string(index), "expected string, got " + std::string(parsed[index].type_name()));
    }
    out.push_back(toPlatform(absolute(parsed[index].get<std::string>(), windows), windows));
  }
  return out;
}

}  // namespace lazycode::schema::database_path
