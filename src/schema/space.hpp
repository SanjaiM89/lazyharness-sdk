#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::space {

// Client-chosen namespace: 1-128 letters, digits, '.', '_' or '-'.
using Name = std::string;
bool isValidName(std::string_view value);

// 1 to 1024 UTF-16 code units.
using Key = std::string;
bool isValidKey(std::string_view value);

// An opaque string the server stores and sends back unchanged.
using Value = std::string;

// A value always goes out as one event, so a write's values are capped at
// 1 MiB of UTF-8 in total.
inline constexpr size_t maxValueBytes = 1024 * 1024;

struct Entry {
  Key key;
  Value value;

  bool operator==(const Entry &) const = default;
};

// One change of a write: a value sets the space's key, null deletes it.
struct Change {
  Name space;
  Key key;
  std::optional<Value> value;

  bool operator==(const Change &) const = default;
};

// Changes one write commits at most, across all its spaces.
inline constexpr int64_t maxChanges = 1024;
// Spaces one sync, subscribe or unsubscribe names at most.
inline constexpr int64_t maxSpaces = 100;

// Server-issued, per space: every write in a space gets the next revision,
// and revisions are never reused.
using Revision = int64_t;
// Identifies the database that issued a space's revisions.
using Epoch = std::string;
// An opaque position in a space, issued by the server.
using Cursor = std::string;

struct Snapshot {
  Name space;
  Epoch epoch;
  Revision revision = 0;
  std::vector<Entry> entries;
  Cursor cursor;
  std::optional<Cursor> next;

  bool operator==(const Snapshot &) const = default;
};

struct Delta {
  Name space;
  Epoch epoch;
  Revision revision = 0;
  std::vector<Entry> entries;
  Cursor cursor;
  std::optional<Cursor> next;
  std::vector<Key> deleted;

  bool operator==(const Delta &) const = default;
};

using Page = std::variant<Snapshot, Delta>;

namespace events {

// Sent instead of the changes when they no longer fit one batch or the cursor
// is unusable: sync and subscribe again.
const event::Definition &Resync();
const event::Definition &Updated();
const event::Definition &Deleted();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::space

namespace lazycode::schema {

template <>
struct Codec<space::Page> {
  static space::Page decode(const Json &value);
  static Json encode(const space::Page &value);
};

}  // namespace lazycode::schema
