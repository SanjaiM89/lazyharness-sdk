#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::util::private_executable {

struct InstallInput {
  std::string root;
  std::string name;
  std::string version;
  std::string sha256;
  std::function<std::vector<std::uint8_t>()> read;
  // Reinstall a cached copy that fails validation instead of failing.
  bool replaceInvalid = false;
};

struct WriteInput {
  std::string directory;
  std::string destination;
  std::string name;
  std::vector<std::uint8_t> bytes;
  std::string sha256;
};

std::string sha256(const std::vector<std::uint8_t> &bytes);

// Copies an embedded executable into `<root>/<version>-<sha16>/<name>`, in
// directories only the current user can write, and returns its path. A copy
// already there is checked against `sha256` before reuse.
std::string install(const InstallInput &input);

// Writes `bytes` to `destination` through a temporary file and a rename, so no
// one runs a partly written copy.
std::string write(const WriteInput &input);

void privateDirectory(const std::string &directory, const std::string &name);

}  // namespace lazycode::util::private_executable
