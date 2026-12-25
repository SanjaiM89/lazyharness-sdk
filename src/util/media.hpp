#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::media {

enum class AssetType { image, video, audio, document };

std::string_view toString(AssetType type);

// The images, videos, audio files and documents that sessions show, keyed by
// lower-case extension.
const std::map<std::string, std::string> &assetExtensions();

// Path semantics of the server that owns the paths: POSIX or Win32.
class PathFlavor {
 public:
  explicit PathFlavor(bool windows) : windows_(windows) {}

  [[nodiscard]] bool isWindows() const { return windows_; }
  [[nodiscard]] bool isAbsolute(std::string_view path) const;
  [[nodiscard]] std::string normalize(std::string_view path) const;
  [[nodiscard]] std::string join(const std::vector<std::string> &parts) const;
  [[nodiscard]] std::string resolve(std::string_view from, std::string_view to) const;
  [[nodiscard]] std::string relative(std::string_view from, std::string_view to) const;
  [[nodiscard]] std::string basename(std::string_view path) const;
  [[nodiscard]] std::string extname(std::string_view path) const;

  bool operator==(const PathFlavor &other) const { return windows_ == other.windows_; }

 private:
  std::vector<std::string> split(std::string_view path) const;
  char separator() const { return windows_ ? '\\' : '/'; }
  bool isSeparator(char value) const;

  bool windows_;
};

PathFlavor pathFlavor(std::string_view directory);

std::optional<std::string> assetMime(std::string_view name, const PathFlavor &flavor);
std::optional<std::string> assetMime(std::string_view name);
std::optional<AssetType> assetType(std::string_view mime, std::optional<std::string_view> name = std::nullopt);

struct Mention {
  std::string text;
  std::string mime;
  std::vector<std::string> candidates;
};

// One media file a reply names, per text part, each file once, first mention
// first.
std::vector<std::vector<Mention>> mentionedAssets(const std::vector<std::string> &texts,
                                                 const std::string &directory,
                                                 const std::optional<std::string> &home = std::nullopt);

bool networkPath(std::string_view file);

// The server path a file:// URL names, or nothing for one with a host, a
// fragment or a malformed escape.
std::optional<std::string> fileURLPath(std::string_view mention);

}  // namespace lazycode::util::media
