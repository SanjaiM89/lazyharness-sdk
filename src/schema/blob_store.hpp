#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/session_id.hpp"
#include "util/result.hpp"

namespace lazycode::schema::blob_store {

// A stored blob such as a generated video or an uploaded image. Strict,
// because the server names files after it:
// blob_ + 12 lowercase hex + 14 base62 characters.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();

// Client-owned annotations, opaque to the server.
using Metadata = std::map<std::string, Json>;
// The server takes at most this many bytes of metadata as JSON.
inline constexpr size_t metadataLimit = 100 * 1024;

struct Time {
  double created = 0;
  double updated = 0;

  bool operator==(const Time &) const = default;
};

// Display size in pixels, rotation applied, read from the bytes when stored.
struct Size {
  double width = 0;
  double height = 0;

  bool operator==(const Size &) const = default;
};

// What the blob is, from its type: the facts read from its bytes depend on it.
enum class Kind { image, video, audio, file };
std::string_view toString(Kind value);

struct Info {
  Kind type = Kind::file;
  ID id;
  std::optional<session_id::SessionID> sessionID;
  std::string mime;
  double bytes = 0;
  std::optional<std::string> name;
  std::optional<Metadata> metadata;
  Time time;
  // Only image and video carry a size.
  std::optional<Size> size;
  // Only video and audio carry a duration.
  std::optional<double> durationMs;

  bool operator==(const Info &) const = default;
};

enum class Direction { previous, next };
std::string_view toString(Direction value);

// Carries the filter of the request that produced it and the blob the next
// page starts after.
struct ListAnchor {
  std::optional<session_id::SessionID> sessionID;
  std::optional<std::string> mime;
  double time = 0;
  ID id;
  Direction direction = Direction::next;

  bool operator==(const ListAnchor &) const = default;
};

using ListCursor = std::string;

ListCursor makeListCursor(const ListAnchor &input);
// Fails with "Invalid cursor" for anything that is not a valid anchor.
Result<ListAnchor, std::string> parseListCursor(std::string_view input);

}  // namespace lazycode::schema::blob_store

namespace lazycode::schema {

template <>
struct Codec<blob_store::Size> {
  static blob_store::Size decode(const Json &value);
  static Json encode(const blob_store::Size &value);
};

template <>
struct Codec<blob_store::Time> {
  static blob_store::Time decode(const Json &value);
  static Json encode(const blob_store::Time &value);
};

template <>
struct Codec<blob_store::ListAnchor> {
  static blob_store::ListAnchor decode(const Json &value);
};

template <>
struct Codec<blob_store::Info> {
  static blob_store::Info decode(const Json &value);
  static Json encode(const blob_store::Info &value);
};

}  // namespace lazycode::schema
