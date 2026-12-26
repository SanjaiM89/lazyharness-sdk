#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/skill.hpp"

namespace lazycode::schema::skill_core {

using FilePath = std::string;

inline constexpr std::string_view manifest = "SKILL.md";

std::string uri(const skill::ID &id);
std::string uri(const skill::ID &id, std::string_view file);
bool isUri(std::string_view value);

struct DiskLocation {
  std::string directory;

  bool operator==(const DiskLocation &) const = default;
};

struct VirtualLocation {
  bool operator==(const VirtualLocation &) const = default;
};

using Location = std::variant<DiskLocation, VirtualLocation>;

Location locate(const skill::Info &skill);

std::optional<FilePath> parseFilePath(std::string_view value);

struct Address {
  skill::ID id;
  std::optional<FilePath> file;
  std::string uri;

  bool operator==(const Address &) const = default;
};

std::optional<Address> parseAddress(std::string_view value);

std::string toModelOutput(const skill::Info &skill, const std::vector<std::string> &files);

struct Prepared {
  std::string directory;
  std::string output;

  bool operator==(const Prepared &) const = default;
};

using Scan = std::function<std::vector<std::string>(const std::string &directory, const std::string &pattern)>;

// Prepares the model-facing skill output. Virtual skills list up to ten sorted
// virtual files other than SKILL.md; disk skills scan their folder when the
// skill path itself is named SKILL.md. The default scanner uses the filesystem
// glob scanner with absolute files, dot paths and ignored directories.
Prepared prepare(const skill::Info &skill, const std::optional<std::vector<FilePath>> &virtualFiles = std::nullopt,
                 const Scan &scan = {});

}  // namespace lazycode::schema::skill_core
