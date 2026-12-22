#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/file_diff.hpp"
#include "schema/session_message.hpp"
#include "schema/snapshot.hpp"

namespace lazycode::schema::session_revert {

struct Revert {
  session_message::ID messageID;
  // Legacy V1 compatibility state.
  std::optional<std::string> partID;
  std::optional<snapshot::ID> snapshot;
  std::optional<std::vector<file_diff::Info>> files;

  bool operator==(const Revert &) const = default;
};

struct FileDiffV1 {
  std::string path;
  file_diff::Status status = file_diff::Status::modified;
  double additions = 0;
  double deletions = 0;
  std::string patch;

  bool operator==(const FileDiffV1 &) const = default;
};

struct RevertV1 {
  session_message::ID messageID;
  std::optional<std::string> partID;
  std::optional<std::string> snapshot;
  std::optional<std::string> diff;
  std::optional<std::vector<FileDiffV1>> files;

  bool operator==(const RevertV1 &) const = default;
};

// Storage decoder for revert state written before FileDiff became canonical.
// Both the current and the legacy stored shape are accepted; encoding writes
// the current shape.
Revert decodePersistedRevert(const Json &value);
Json encodePersistedRevert(const Revert &value);

}  // namespace lazycode::schema::session_revert

namespace lazycode::schema {

template <>
struct Codec<session_revert::Revert> {
  static session_revert::Revert decode(const Json &value);
  static Json encode(const session_revert::Revert &value);
};

template <>
struct Codec<session_revert::RevertV1> {
  static session_revert::RevertV1 decode(const Json &value);
  static Json encode(const session_revert::RevertV1 &value);
};

}  // namespace lazycode::schema
