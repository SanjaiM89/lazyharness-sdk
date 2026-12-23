#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::event {

// Durable schema version of one event type, from the event definition that
// committed it.
struct DurableEnvelope {
  std::string aggregateID;
  int64_t seq = 0;
  int64_t version = 1;

  bool operator==(const DurableEnvelope &) const = default;
};

struct DurableInfo {
  int64_t version = 1;
  std::string aggregate;

  bool operator==(const DurableInfo &) const = default;
};

enum class Durability { durable, ephemeral };

struct Input;

// One event type's contract: type name, durability, and the codecs for its
// data. Copies share identity, like the schema values upstream.
class Definition {
 public:
  Definition() = default;

  [[nodiscard]] const std::string &type() const;
  [[nodiscard]] const std::string &identifier() const;
  [[nodiscard]] Durability durability() const;
  [[nodiscard]] const std::optional<DurableInfo> &durable() const;
  [[nodiscard]] bool isDurable() const { return durable().has_value(); }

  // The data object alone, with unknown keys stripped and declared fields
  // normalized.
  Result<Json, DecodeError> decodeData(const Json &value) const;
  Json encodeData(const Json &value) const;

  // The full event payload, including id, created, type, durable envelope and
  // location.
  Result<Json, DecodeError> decodePayload(const Json &value) const;
  Json encodePayload(const Json &value) const;

  bool operator==(const Definition &other) const { return identity_ == other.identity_; }
  bool operator!=(const Definition &other) const { return !(*this == other); }

 private:
  friend Definition durable(Input input);
  friend Definition ephemeral(Input input);
  struct State;
  explicit Definition(std::shared_ptr<const State> state) : state_(std::move(state)) {}
  std::shared_ptr<const State> state_;
  const void *identity_ = nullptr;
};

struct Field {
  std::string name;
  bool optional = false;
  std::function<Result<Json, DecodeError>(const Json &)> decode;
  std::function<Json(const Json &)> encode;
  // Applied when the key is missing on decode (a decoding default); encoding
  // still requires the key, like Effect's withDecodingDefault.
  std::optional<Json> decodingDefault;
};

// A required field holding T.
template <class T>
Field field(std::string name) {
  return Field{
      std::move(name),
      false,
      [](const Json &value) -> Result<Json, DecodeError> {
        return decode<T>(value).map([](const T &decoded) { return encodeValue(decoded); });
      },
      [](const Json &value) -> Json { return encodeValue(decodeValue<T>(value)); },
  };
}

// A required field holding T that falls back to a default when missing.
template <class T>
Field fieldWithDefault(std::string name, T fallback) {
  Field result = field<T>(std::move(name));
  result.decodingDefault = encodeValue(fallback);
  return result;
}

// A field that may be missing (optionalKey). A present null still goes through
// T's codec.
template <class T>
Field optionalField(std::string name) {
  return Field{
      std::move(name),
      true,
      [](const Json &value) -> Result<Json, DecodeError> {
        return decode<T>(value).map([](const T &decoded) { return encodeValue(decoded); });
      },
      [](const Json &value) -> Json { return encodeValue(decodeValue<T>(value)); },
  };
}

struct Input {
  std::string type;
  std::optional<std::string> identifier;
  std::optional<DurableInfo> durable;
  std::vector<Field> schema;
};

Definition durable(Input input);
Definition ephemeral(Input input);

// Object.freeze(definitions): the returned snapshot never changes.
std::vector<Definition> inventory(std::vector<Definition> definitions);

// Latest definition per type; durable definitions with different versions keep
// the highest, and any other duplicate throws.
std::map<std::string, Definition> latest(const std::vector<Definition> &definitions);

std::string versionedType(const std::string &type, int64_t version);

// Durable definitions indexed by `type.version`.
std::map<std::string, Definition> durableMap(const std::vector<Definition> &definitions);

}  // namespace lazycode::schema::event
