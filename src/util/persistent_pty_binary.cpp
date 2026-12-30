#include "util/persistent_pty_binary.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "util/private_executable.hpp"

namespace lazycode::util::persistent_pty_binary {

namespace {

std::vector<std::uint8_t> readFile(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Could not read embedded persistent pty binary: " + path);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

}  // namespace

std::optional<std::string> processEnvironmentOverride() {
  if (const char *value = std::getenv("OPENCODE_PTY_BIN")) return std::string(value);
  return std::nullopt;
}

std::string resolveNode() { return resolveNode(processEnvironmentOverride()); }

std::string resolveNode(const std::optional<std::string> &environmentOverride) {
  if (environmentOverride && !environmentOverride->empty()) return *environmentOverride;
  return std::string(defaultBinary);
}

std::string resolveBun(const std::string &bin, const Asset &asset) {
  return resolveBun(bin, asset, processEnvironmentOverride());
}

std::string resolveBun(const std::string &bin, const Asset &asset,
                       const std::optional<std::string> &environmentOverride, Read read) {
  if (environmentOverride && !environmentOverride->empty()) return *environmentOverride;

  if (const auto *path = std::get_if<std::string>(&asset)) {
    if (!path->empty()) return *path;
    return std::string(defaultBinary);
  }

  if (const auto *embedded = std::get_if<EmbeddedAsset>(&asset)) {
    const std::string root = (std::filesystem::path(bin) / "opencode-pty").string();
    Read reader = std::move(read);
    if (!reader) {
      const std::string path = embedded->path;
      reader = [path] { return readFile(path); };
    }
    return private_executable::install(private_executable::InstallInput{
        .root = root,
        .name = "opencode-pty",
        .version = embedded->version,
        .sha256 = embedded->sha256,
        .read = std::move(reader),
        .replaceInvalid = false,
    });
  }

  return std::string(defaultBinary);
}

std::string resolveWorkerd() { throw std::runtime_error("Persistent PTYs are unavailable in this runtime"); }

}  // namespace lazycode::util::persistent_pty_binary
