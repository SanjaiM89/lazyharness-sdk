#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/file_diff.hpp"

namespace lazycode::schema::vcs {

struct Branch {
  std::optional<std::string> current;
  std::optional<std::string> default_;

  bool operator==(const Branch &) const = default;
};

struct Info {
  std::optional<std::string> provider;
  Branch branch;

  bool operator==(const Info &) const = default;
};

using BranchList = std::vector<std::string>;

enum class BaseSource { reflog, default_ };
std::string_view toString(BaseSource value);

struct Base {
  std::string name;
  std::string ref;
  BaseSource source = BaseSource::reflog;

  bool operator==(const Base &) const = default;
};

enum class Mode { working, branch, committed };
std::string_view toString(Mode value);
std::optional<Mode> modeFromString(std::string_view value);

// How a diff lists untracked files: one by one, or each untracked folder as
// one dir/ entry.
enum class Untracked { files, folders };
std::string_view toString(Untracked value);
std::optional<Untracked> untrackedFromString(std::string_view value);

struct FileStatus {
  std::string file;
  int64_t additions = 0;
  int64_t deletions = 0;
  file_diff::Status status = file_diff::Status::modified;

  bool operator==(const FileStatus &) const = default;
};

}  // namespace lazycode::schema::vcs

namespace lazycode::schema {

template <>
struct Codec<vcs::Branch> {
  static vcs::Branch decode(const Json &value);
  static Json encode(const vcs::Branch &value);
};

template <>
struct Codec<vcs::Info> {
  static vcs::Info decode(const Json &value);
  static Json encode(const vcs::Info &value);
};

template <>
struct Codec<vcs::Base> {
  static vcs::Base decode(const Json &value);
  static Json encode(const vcs::Base &value);
};

template <>
struct Codec<vcs::Mode> {
  static vcs::Mode decode(const Json &value);
  static Json encode(vcs::Mode value);
};

template <>
struct Codec<vcs::Untracked> {
  static vcs::Untracked decode(const Json &value);
  static Json encode(vcs::Untracked value);
};

template <>
struct Codec<vcs::FileStatus> {
  static vcs::FileStatus decode(const Json &value);
  static Json encode(const vcs::FileStatus &value);
};

}  // namespace lazycode::schema
