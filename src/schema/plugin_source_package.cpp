#include "schema/plugin_source_package.hpp"

#include <cstdint>
#include <filesystem>
#include <string>

#include "util/media.hpp"

namespace lazycode::schema::plugin::source_package {
namespace {

// Node's path.posix.dirname for the POSIX flavor used by the port.
std::string dirname(std::string_view path) {
  if (path.empty()) return ".";
  const bool hasRoot = path.front() == '/';
  std::int64_t end = -1;
  bool matchedSlash = true;
  for (std::int64_t index = static_cast<std::int64_t>(path.size()) - 1; index >= 1; --index) {
    if (path[static_cast<std::size_t>(index)] == '/') {
      if (!matchedSlash) {
        end = index;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end == -1) return hasRoot ? "/" : ".";
  if (hasRoot && end == 1) return "//";
  return std::string(path.substr(0, static_cast<std::size_t>(end)));
}

std::string packageName(std::string_view specifier) {
  const std::size_t firstSlash = specifier.find('/');
  if (specifier.starts_with("@")) {
    if (firstSlash == std::string_view::npos) return std::string(specifier);
    const std::size_t secondSlash = specifier.find('/', firstSlash + 1);
    return std::string(specifier.substr(0, secondSlash));
  }
  return std::string(specifier.substr(0, firstSlash));
}

}  // namespace

std::optional<std::string> missingPackageTarget(std::string_view specifier, std::string_view importer,
                                                const Exists &exists) {
  if (specifier.starts_with("#")) return std::nullopt;
  const std::string name = packageName(specifier);
  const std::string start = dirname(importer);
  const auto hasManifest = [&](const std::string &directory) {
    const std::string manifest = util::media::PathFlavor(false).join({directory, "package.json"});
    if (exists) return exists(manifest);
    std::error_code error;
    return std::filesystem::exists(manifest, error);
  };

  for (std::string directory = start;; directory = dirname(directory)) {
    if (hasManifest(directory)) return util::media::PathFlavor(false).join({directory, "node_modules", name});
    if (dirname(directory) == directory) return util::media::PathFlavor(false).join({start, "node_modules", name});
  }
}

}  // namespace lazycode::schema::plugin::source_package
