#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::environment {

// An environment's name: what a path will later use to say where it lives.
using ID = std::string;

// The server's own Location/environment name. Unlike core's Environment.local
// flag, this still matches on runtimes without a local host OS (such as
// workerd) so bare server Locations remain distinct from sandboxed workspace
// Locations.
inline ID localID() { return "local"; }

// Where a file or a directory is: an absolute path in an environment.
struct Place {
  std::string absolute;
  struct Environment {
    ID id;

    bool operator==(const Environment &) const = default;
  } environment;

  bool operator==(const Place &) const = default;
};

enum class FileType { file, directory, symlink, other };
std::string_view toString(FileType value);

struct FileInfo {
  FileType type = FileType::file;
  double size = 0;
  double mtimeMs = 0;
};

struct DirEntry {
  std::string name;
  FileType type = FileType::file;
};

struct NotFound {
  std::string path;

  bool operator==(const NotFound &) const = default;
};

struct WrongKind {
  std::string path;
  FileType actual = FileType::file;

  bool operator==(const WrongKind &) const = default;
};

struct Failed {
  std::string path;
  // Schema.Defect: an opaque thrown value carried as JSON.
  Json cause;
  // True when the failure came from a temporary link or transport drop rather
  // than the target path itself.
  std::optional<bool> transient;

  bool operator==(const Failed &) const = default;
};

using FileError = std::variant<NotFound, WrongKind, Failed>;

// Ready, Cold (not running now, woken by its first operation), or Unavailable
// with the reason.
struct Availability {
  enum class Tag { ready, cold, unavailable };
  Tag tag = Tag::ready;
  // Only set for unavailable: the error's message.
  std::string error;

  bool operator==(const Availability &) const = default;
};

}  // namespace lazycode::schema::environment

namespace lazycode::schema {

template <>
struct Codec<environment::Place> {
  static environment::Place decode(const Json &value);
  static Json encode(const environment::Place &value);
};

template <>
struct Codec<environment::FileType> {
  static environment::FileType decode(const Json &value);
  static Json encode(environment::FileType value);
};

template <>
struct Codec<environment::FileError> {
  static environment::FileError decode(const Json &value);
  static Json encode(const environment::FileError &value);
};

}  // namespace lazycode::schema
