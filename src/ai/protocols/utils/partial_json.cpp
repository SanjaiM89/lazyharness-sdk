#include "ai/protocols/utils/partial_json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace lazycode::ai::protocols::utils::partial_json {

namespace {

namespace json_util = lazycode::ai::utils::json;
using json_util::Json;

// JavaScript String.prototype.substring: clamps to [0, length] and swaps a
// reversed range, unlike C++ substr.
std::string jsSubstring(std::string_view text, long long start, long long end) {
  const long long length = static_cast<long long>(text.size());
  start = std::clamp(start, 0LL, length);
  end = std::clamp(end, 0LL, length);
  if (start > end) std::swap(start, end);
  return std::string(text.substr(static_cast<size_t>(start), static_cast<size_t>(end - start)));
}

long long lastIndexOf(std::string_view text, char needle) {
  const size_t found = text.find_last_of(needle);
  return found == std::string_view::npos ? -1 : static_cast<long long>(found);
}

std::string trim(std::string_view text) {
  constexpr std::string_view whitespace = " \t\n\r\v\f";
  const size_t start = text.find_first_not_of(whitespace);
  if (start == std::string_view::npos) return {};
  const size_t end = text.find_last_not_of(whitespace);
  return std::string(text.substr(start, end - start + 1));
}

std::string decodeJsonString(std::string_view text) {
  const Json value = json_util::decodeJson(text);
  if (!value.is_string()) throw std::runtime_error("expected a JSON string");
  return value.get<std::string>();
}

// Escapes invalid string escapes and raw control characters.
std::string repairJSON(std::string_view input) {
  std::string repaired;
  bool quoted = false;
  for (size_t index = 0; index < input.size(); ++index) {
    const char character = input[index];
    if (!quoted) {
      repaired += character;
      if (character == '"') quoted = true;
      continue;
    }
    if (character == '"') {
      repaired += character;
      quoted = false;
      continue;
    }
    if (character == '\\') {
      const char next = index + 1 < input.size() ? input[index + 1] : '\0';
      const auto hexDigits = [&] {
        if (index + 6 > input.size()) return false;
        for (size_t offset = 2; offset < 6; ++offset) {
          if (std::isxdigit(static_cast<unsigned char>(input[index + offset])) == 0) return false;
        }
        return true;
      };
      if (next == 'u' && hexDigits()) {
        repaired += input.substr(index, 6);
        index += 5;
        continue;
      }
      if (next != '\0' && std::string_view("\"\\/bfnrtu").find(next) != std::string_view::npos) {
        repaired += '\\';
        repaired += next;
        index++;
        continue;
      }
      repaired += "\\\\";
      continue;
    }
    const auto code = static_cast<unsigned char>(character);
    if (code <= 0x1f) {
      char buffer[8];
      std::snprintf(buffer, sizeof(buffer), "\\u%04x", code);
      repaired += buffer;
    } else {
      repaired += character;
    }
  }
  return repaired;
}

[[noreturn]] void markPartial(size_t index, std::string_view message) {
  throw PartialJSON(std::string(message) + " at position " + std::to_string(index));
}

[[noreturn]] void throwMalformed(size_t index, std::string_view message) {
  throw MalformedJSON(std::string(message) + " at position " + std::to_string(index));
}

Json parsePartial(std::string_view jsonString, int allow) {
  const size_t length = jsonString.size();
  size_t index = 0;

  const auto charAt = [&](size_t position) -> char { return position < length ? jsonString[position] : '\0'; };
  const auto slice = [&](size_t from, size_t to) { return std::string(jsonString.substr(from, to - from)); };

  const auto skipBlank = [&]() {
    while (index < length && std::string_view(" \n\r\t").find(jsonString[index]) != std::string_view::npos) index++;
  };

  std::function<std::string()> parseStr;
  std::function<Json()> parseAny;
  std::function<Json()> parseObj;
  std::function<Json()> parseArr;
  std::function<Json()> parseNum;

  parseAny = [&]() -> Json {
    skipBlank();
    if (index >= length) markPartial(index, "Unexpected end of input");
    if (charAt(index) == '"') return parseStr();
    if (charAt(index) == '{') return parseObj();
    if (charAt(index) == '[') return parseArr();
    if (slice(index, std::min(index + 4, length)) == "null" ||
        ((Allow::NULL_ & allow) && length - index < 4 &&
         std::string_view("null").starts_with(jsonString.substr(index)))) {
      index += 4;
      return nullptr;
    }
    if (slice(index, std::min(index + 4, length)) == "true" ||
        ((Allow::BOOL & allow) && length - index < 4 &&
         std::string_view("true").starts_with(jsonString.substr(index)))) {
      index += 4;
      return true;
    }
    if (slice(index, std::min(index + 5, length)) == "false" ||
        ((Allow::BOOL & allow) && length - index < 5 &&
         std::string_view("false").starts_with(jsonString.substr(index)))) {
      index += 5;
      return false;
    }
    if (slice(index, std::min(index + 8, length)) == "Infinity" ||
        ((Allow::Infinity & allow) && length - index < 8 &&
         std::string_view("Infinity").starts_with(jsonString.substr(index)))) {
      index += 8;
      return std::numeric_limits<double>::infinity();
    }
    if (slice(index, std::min(index + 9, length)) == "-Infinity" ||
        ((Allow::_INFINITY & allow) && 1 < length - index && length - index < 9 &&
         std::string_view("-Infinity").starts_with(jsonString.substr(index)))) {
      index += 9;
      return -std::numeric_limits<double>::infinity();
    }
    if (slice(index, std::min(index + 3, length)) == "NaN" ||
        ((Allow::NaN & allow) && length - index < 3 && std::string_view("NaN").starts_with(jsonString.substr(index)))) {
      index += 3;
      return std::numeric_limits<double>::quiet_NaN();
    }
    return parseNum();
  };

  parseStr = [&]() -> std::string {
    const size_t start = index;
    bool escape = false;
    index++;
    while (index < length && (charAt(index) != '"' || (escape && charAt(index - 1) == '\\'))) {
      escape = charAt(index) == '\\' ? !escape : false;
      index++;
    }
    if (charAt(index) == '"') {
      const long long end = static_cast<long long>(++index) - (escape ? 1 : 0);
      try {
        return decodeJsonString(jsSubstring(jsonString, static_cast<long long>(start), end));
      } catch (const std::exception &error) {
        throwMalformed(index, error.what());
      }
    }
    if (Allow::STR & allow) {
      try {
        return decodeJsonString(jsSubstring(jsonString, static_cast<long long>(start),
                                           static_cast<long long>(index) - (escape ? 1 : 0)) +
                                "\"");
      } catch (...) {
        return decodeJsonString(jsSubstring(jsonString, static_cast<long long>(start), lastIndexOf(jsonString, '\\')) +
                                "\"");
      }
    }
    markPartial(index, "Unterminated string literal");
  };

  parseObj = [&]() -> Json {
    index++;
    skipBlank();
    Json object = Json::object();
    try {
      while (charAt(index) != '}') {
        skipBlank();
        if (index >= length && (Allow::OBJ & allow)) return object;
        const std::string key = parseStr();
        skipBlank();
        index++;
        try {
          object[key] = parseAny();
        } catch (...) {
          if (Allow::OBJ & allow) return object;
          throw;
        }
        skipBlank();
        if (charAt(index) == ',') index++;
      }
    } catch (...) {
      if (Allow::OBJ & allow) return object;
      markPartial(index, "Expected '}' at end of object");
    }
    index++;
    return object;
  };

  parseArr = [&]() -> Json {
    index++;
    Json array = Json::array();
    try {
      while (charAt(index) != ']') {
        array.push_back(parseAny());
        skipBlank();
        if (charAt(index) == ',') index++;
      }
    } catch (...) {
      if (Allow::ARR & allow) return array;
      markPartial(index, "Expected ']' at end of array");
    }
    index++;
    return array;
  };

  parseNum = [&]() -> Json {
    if (index == 0) {
      if (jsonString == "-") throwMalformed(index, "Not sure what '-' is");
      try {
        return json_util::decodeJson(jsonString);
      } catch (const std::exception &error) {
        if (Allow::NUM & allow) {
          try {
            return json_util::decodeJson(
                jsSubstring(jsonString, 0, lastIndexOf(jsonString, 'e')));
          } catch (...) {
          }
        }
        throwMalformed(index, error.what());
      }
    }

    const size_t start = index;
    if (charAt(index) == '-') index++;
    while (index < length && std::string_view(",]}").find(charAt(index)) == std::string_view::npos) index++;
    if (index == length && !(Allow::NUM & allow)) markPartial(index, "Unterminated number literal");

    try {
      return json_util::decodeJson(jsSubstring(jsonString, static_cast<long long>(start),
                                                 static_cast<long long>(index)));
    } catch (const std::exception &error) {
      const std::string text = jsSubstring(jsonString, static_cast<long long>(start), static_cast<long long>(index));
      if (text == "-") markPartial(index, "Not sure what '-' is");
      try {
        return json_util::decodeJson(jsSubstring(jsonString, static_cast<long long>(start),
                                                   lastIndexOf(jsonString, 'e')));
      } catch (...) {
      }
      throwMalformed(index, error.what());
    }
  };

  return parseAny();
}

}  // namespace

Json parseJSON(std::string_view jsonString, int allowPartial) {
  const std::string input = trim(jsonString);
  if (input.empty()) throw std::runtime_error(std::string(jsonString) + " is empty");
  try {
    return json_util::decodeJson(input);
  } catch (...) {
  }

  const std::string repaired = repairJSON(input);
  if (repaired != input) {
    try {
      return json_util::decodeJson(repaired);
    } catch (...) {
    }
  }

  try {
    return parsePartial(input, allowPartial);
  } catch (...) {
    if (repaired != input) return parsePartial(repaired, allowPartial);
    throw;
  }
}

Json parse(std::string_view jsonString, int allowPartial) { return parseJSON(jsonString, allowPartial); }

}  // namespace lazycode::ai::protocols::utils::partial_json
