#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::instruction {

// A namespaced instruction key: `namespace/name`.
using Key = std::string;
bool isValidKey(std::string_view value);

// Lower-case hex SHA-256 of an instruction's contents.
using Hash = std::string;
bool isValidHash(std::string_view value);

// Record(Key, Hash): every key is validated.
struct Values {
  std::map<Key, Hash> entries;

  bool operator==(const Values &) const = default;
};

// Union([Hash, Removed]): "removed" is the literal, anything else must be a hash.
struct DeltaValue {
  std::optional<Hash> hash;
  bool removed = false;

  bool operator==(const DeltaValue &) const = default;
};

using Delta = std::map<std::string, DeltaValue>;

}  // namespace lazycode::schema::instruction

namespace lazycode::schema {

template <>
struct Codec<instruction::Values> {
  static instruction::Values decode(const Json &value);
  static Json encode(const instruction::Values &value);
};

template <>
struct Codec<instruction::DeltaValue> {
  static instruction::DeltaValue decode(const Json &value);
  static Json encode(const instruction::DeltaValue &value);
};

}  // namespace lazycode::schema
