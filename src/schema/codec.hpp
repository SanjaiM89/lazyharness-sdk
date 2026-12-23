#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/result.hpp"

namespace lazycode::schema {

using Json = nlohmann::json;

struct Issue {
  std::string path;
  std::string message;
};

struct DecodeError {
  std::vector<Issue> issues;

  std::string message() const;
};

// Thrown while constructing a struct; the public decode wrappers turn it into
// a Result error.
class DecodeFailure : public std::exception {
 public:
  explicit DecodeFailure(DecodeError error);
  [[nodiscard]] const char *what() const noexcept override;

  DecodeError error;

 private:
  std::string rendered_;
};

// Per-type codecs. The primary template is specialized next to each schema
// struct.
template <class T>
struct Codec;

template <class T>
T decodeValue(const Json &value) {
  return Codec<T>::decode(value);
}

template <class T>
Json encodeValue(const T &value) {
  return Codec<T>::encode(value);
}

// Schema.decodeUnknown equivalent: never throws, reports issues.
template <class T>
Result<T, DecodeError> decode(const Json &value) {
  try {
    return Result<T, DecodeError>::ok(decodeValue<T>(value));
  } catch (const DecodeFailure &failure) {
    return Result<T, DecodeError>::err(failure.error);
  }
}

// Schema.decodeUnknownSync equivalent: throws on failure.
template <class T>
T decodeSync(const Json &value) {
  return decodeValue<T>(value);
}

template <class T>
Json encode(const T &value) {
  return encodeValue<T>(value);
}

// --- primitive codecs -------------------------------------------------------

namespace detail {

[[noreturn]] inline void mismatch(std::string_view expected, const Json &value) {
  throw DecodeFailure{DecodeError{
      {Issue{"", "expected " + std::string(expected) + ", got " + std::string(value.type_name())}}}};
}

inline bool integral(const Json &value) {
  if (!value.is_number()) return false;
  if (value.is_number_integer() || value.is_number_unsigned()) return true;
  const double number = value.get<double>();
  return std::isfinite(number) && number == std::floor(number);
}

}  // namespace detail

template <>
struct Codec<std::string> {
  static std::string decode(const Json &value) {
    if (!value.is_string()) detail::mismatch("string", value);
    return value.get<std::string>();
  }
  static Json encode(const std::string &value) { return value; }
};

template <>
struct Codec<bool> {
  static bool decode(const Json &value) {
    if (!value.is_boolean()) detail::mismatch("boolean", value);
    return value.get<bool>();
  }
  static Json encode(bool value) { return value; }
};

template <>
struct Codec<int64_t> {
  static int64_t decode(const Json &value) {
    if (!detail::integral(value)) detail::mismatch("integer", value);
    return value.get<int64_t>();
  }
  static Json encode(int64_t value) { return value; }
};

template <>
struct Codec<int32_t> {
  static int32_t decode(const Json &value) {
    if (!detail::integral(value)) detail::mismatch("integer", value);
    return value.get<int32_t>();
  }
  static Json encode(int32_t value) { return value; }
};

template <>
struct Codec<uint32_t> {
  static uint32_t decode(const Json &value) {
    if (!detail::integral(value)) detail::mismatch("integer", value);
    const int64_t number = value.get<int64_t>();
    if (number < 0) detail::mismatch("non-negative integer", value);
    return static_cast<uint32_t>(number);
  }
  static Json encode(uint32_t value) { return value; }
};

template <>
struct Codec<double> {
  static double decode(const Json &value) {
    if (!value.is_number()) detail::mismatch("number", value);
    return value.get<double>();
  }
  static Json encode(double value) { return value; }
};

template <>
struct Codec<Json> {
  static Json decode(const Json &value) { return value; }
  static Json encode(const Json &value) { return value; }
};

template <class T>
struct Codec<std::optional<T>> {
  static std::optional<T> decode(const Json &value) {
    if (value.is_null()) return std::nullopt;
    return decodeValue<T>(value);
  }
  static Json encode(const std::optional<T> &value) {
    if (!value) return nullptr;
    return encodeValue(*value);
  }
};

template <class T, size_t N>
struct Codec<std::array<T, N>> {
  static std::array<T, N> decode(const Json &value) {
    if (!value.is_array() || value.size() != N) detail::mismatch("array of " + std::to_string(N), value);
    std::array<T, N> out;
    for (size_t index = 0; index < N; index++) out[index] = decodeValue<T>(value[index]);
    return out;
  }
  static Json encode(const std::array<T, N> &value) {
    Json out = Json::array();
    for (const T &item : value) out.push_back(encodeValue(item));
    return out;
  }
};

template <class T>
struct Codec<std::vector<T>> {
  static std::vector<T> decode(const Json &value) {
    if (!value.is_array()) detail::mismatch("array", value);
    std::vector<T> out;
    out.reserve(value.size());
    for (const auto &item : value) out.push_back(decodeValue<T>(item));
    return out;
  }
  static Json encode(const std::vector<T> &value) {
    Json out = Json::array();
    for (const auto &item : value) out.push_back(encodeValue(item));
    return out;
  }
};

template <class T>
struct Codec<std::map<std::string, T>> {
  static std::map<std::string, T> decode(const Json &value) {
    if (!value.is_object()) detail::mismatch("object", value);
    std::map<std::string, T> out;
    for (const auto &[key, item] : value.items()) out.emplace(key, decodeValue<T>(item));
    return out;
  }
  static Json encode(const std::map<std::string, T> &value) {
    Json out = Json::object();
    for (const auto &[key, item] : value) out[key] = encodeValue(item);
    return out;
  }
};

template <class... Ts>
struct Codec<std::variant<Ts...>> {
  static std::variant<Ts...> decode(const Json &value) {
    std::optional<std::variant<Ts...>> result;
    const auto tryOne = [&]<class T>(std::in_place_type_t<T>) {
      if (result) return;
      try {
        result = decodeValue<T>(value);
      } catch (const DecodeFailure &) {
      }
    };
    (tryOne(std::in_place_type<Ts>), ...);
    if (!result) detail::mismatch("one of the union alternatives", value);
    return *result;
  }
  static Json encode(const std::variant<Ts...> &value) {
    return std::visit([](const auto &item) { return encodeValue(item); }, value);
  }
};

// --- fields -----------------------------------------------------------------

// Field access for object structs.
class ObjectDecoder {
 public:
  explicit ObjectDecoder(const Json &value, std::string path = "");

  template <class T>
  T required(std::string_view key) {
    const Json *found = find(key);
    if (!found) fail(key, "missing required property");
    return decodeField<T>(*found, key);
  }

  // Missing keys are absent; null is not accepted, like Effect's optionalKey.
  template <class T>
  std::optional<T> optional(std::string_view key) {
    const Json *found = find(key);
    if (!found) return std::nullopt;
    if (found->is_null()) fail(key, "expected a value, got null");
    return decodeField<T>(*found, key);
  }

  // Schema.withDecodingDefault: the default applies when the key is missing.
  template <class T>
  T withDefault(std::string_view key, T fallback) {
    const Json *found = find(key);
    if (!found) return fallback;
    return decodeField<T>(*found, key);
  }

  // A required field that may be JSON null.
  template <class T>
  std::optional<T> nullable(std::string_view key) {
    const Json *found = find(key);
    if (!found) fail(key, "missing required property");
    if (found->is_null()) return std::nullopt;
    return decodeField<T>(*found, key);
  }

  [[nodiscard]] bool has(std::string_view key) const { return find(key) != nullptr; }
  [[nodiscard]] const Json &value() const { return value_; }
  [[nodiscard]] const std::string &path() const { return path_; }

  [[noreturn]] void fail(std::string_view key, std::string message) const;
  [[noreturn]] void failHere(std::string message) const;

 private:
  template <class T>
  T decodeField(const Json &value, std::string_view key) {
    try {
      return decodeValue<T>(value);
    } catch (const DecodeFailure &failure) {
      throw DecodeFailure{prefixed(failure.error, key)};
    }
  }

  [[nodiscard]] const Json *find(std::string_view key) const;

  DecodeError prefixed(const DecodeError &error, std::string_view key) const;

  const Json &value_;
  std::string path_;
};

// Writes an optional field only when present, like the optional() encode
// transform that drops undefined.
template <class T>
void put(Json &out, const char *key, const std::optional<T> &value) {
  if (value) out[key] = encodeValue(*value);
}

template <class T>
void put(Json &out, const char *key, const T &value) {
  out[key] = encodeValue(value);
}

void putJson(Json &out, const char *key, const Json &value);

}  // namespace lazycode::schema
