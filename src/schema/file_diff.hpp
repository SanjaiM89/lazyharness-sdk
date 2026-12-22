#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::file_diff {

enum class Status { added, deleted, modified };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

struct Info {
  std::string file;
  std::string patch;
  int64_t additions = 0;
  int64_t deletions = 0;
  Status status = Status::modified;
  // Marks the entry a folder listing adds for itself when it stopped before
  // showing or checking every entry.
  std::optional<bool> more;

  bool operator==(const Info &) const = default;
};

// V1 snapshot and persisted session diff shape.
struct LegacyInfo {
  std::optional<std::string> file;
  std::optional<std::string> patch;
  double additions = 0;
  double deletions = 0;
  std::optional<Status> status;

  bool operator==(const LegacyInfo &) const = default;
};

}  // namespace lazycode::schema::file_diff

namespace lazycode::schema {

template <>
struct Codec<file_diff::Status> {
  static file_diff::Status decode(const Json &value);
  static Json encode(file_diff::Status value);
};

template <>
struct Codec<file_diff::Info> {
  static file_diff::Info decode(const Json &value);
  static Json encode(const file_diff::Info &value);
};

template <>
struct Codec<file_diff::LegacyInfo> {
  static file_diff::LegacyInfo decode(const Json &value);
  static Json encode(const file_diff::LegacyInfo &value);
};

}  // namespace lazycode::schema
