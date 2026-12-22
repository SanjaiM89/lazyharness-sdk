#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::instruction_entry {

// Slash-free client-facing key for one API-managed instruction entry.
using Key = std::string;
bool isValidKey(std::string_view value);

struct Info {
  Key key;
  Json value;

  bool operator==(const Info &) const = default;
};

struct SnapshotEntry {
  Key key;
  Json value;
  bool removed;

  bool operator==(const SnapshotEntry &) const = default;
};

using Snapshot = std::vector<SnapshotEntry>;

inline constexpr int MaxValueBytes = 256 * 1024;

struct ValueTooLargeError {
  int actualBytes;
  int maxBytes;
  std::string message;
};

}  // namespace lazycode::schema::instruction_entry

namespace lazycode::schema {

template <>
struct Codec<instruction_entry::Info> {
  static instruction_entry::Info decode(const Json &value);
  static Json encode(const instruction_entry::Info &value);
};

template <>
struct Codec<instruction_entry::SnapshotEntry> {
  static instruction_entry::SnapshotEntry decode(const Json &value);
  static Json encode(const instruction_entry::SnapshotEntry &value);
};

}  // namespace lazycode::schema
