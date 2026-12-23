#include "ai/utils/media_type.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <map>
#include <string>
#include <utility>

namespace lazycode::ai::utils::media_type {

namespace {

std::string ascii(const std::vector<uint8_t> &bytes, size_t start, size_t end) {
  std::string out;
  const size_t last = std::min(end, bytes.size());
  for (size_t index = start; index < last; ++index) out.push_back(static_cast<char>(bytes[index]));
  return out;
}

bool startsWith(const std::vector<uint8_t> &bytes, const std::vector<int> &prefix) {
  if (bytes.size() < prefix.size()) return false;
  for (size_t index = 0; index < prefix.size(); ++index) {
    if (bytes[index] != static_cast<uint8_t>(prefix[index])) return false;
  }
  return true;
}

// Insertion order matters: reverse lookups take the first entry per media
// type, so `jpg` wins over `jpeg` exactly like upstream's object order.
const std::vector<std::pair<std::string, std::string>> &extensions() {
  static const std::vector<std::pair<std::string, std::string>> value = {
      {"png", "image/png"},        {"jpg", "image/jpeg"},       {"jpeg", "image/jpeg"},
      {"gif", "image/gif"},        {"webp", "image/webp"},      {"avif", "image/avif"},
      {"heic", "image/heic"},      {"heif", "image/heif"},      {"pdf", "application/pdf"},
      {"mp4", "video/mp4"},        {"mov", "video/quicktime"},  {"webm", "video/webm"},
      {"mkv", "video/x-matroska"}, {"avi", "video/x-msvideo"},  {"mp3", "audio/mpeg"},
      {"m4a", "audio/mp4"},        {"wav", "audio/wav"},        {"ogg", "audio/ogg"},
      {"flac", "audio/flac"},      {"aac", "audio/aac"},        {"aif", "audio/aiff"},
      {"aiff", "audio/aiff"},      {"txt", "text/plain"},       {"md", "text/markdown"},
      {"csv", "text/csv"},
  };
  return value;
}

const std::map<std::string, std::string> &extensionAliases() {
  static const std::map<std::string, std::string> value = {
      {"audio/mp3", "mp3"},   {"audio/m4a", "m4a"},  {"audio/x-m4a", "m4a"}, {"audio/webm", "webm"},
      {"audio/wave", "wav"},  {"audio/x-wav", "wav"}, {"audio/x-flac", "flac"},
  };
  return value;
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::optional<std::string> extensionMediaType(std::string_view path) {
  const size_t dot = path.find_last_of('.');
  // Upstream slices after lastIndexOf(".") + 1, so a path without a dot is
  // its own extension.
  const std::string extension = lower(std::string(path.substr(dot == std::string_view::npos ? 0 : dot + 1)));
  for (const auto &[known, mediaType] : extensions()) {
    if (known == extension) return mediaType;
  }
  return std::nullopt;
}

}  // namespace

std::optional<std::string> detectMediaType(const std::vector<uint8_t> &bytes) {
  if (startsWith(bytes, {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a})) return "image/png";
  if (startsWith(bytes, {0xff, 0xd8, 0xff})) return "image/jpeg";
  if (startsWith(bytes, {0x47, 0x49, 0x46, 0x38})) return "image/gif";
  if (bytes.size() >= 12 && ascii(bytes, 0, 4) == "RIFF") {
    const std::string riffType = ascii(bytes, 8, 12);
    if (riffType == "WEBP") return "image/webp";
    if (riffType == "WAVE") return "audio/wav";
    if (riffType == "AVI ") return "video/x-msvideo";
  }
  if (bytes.size() >= 12 && ascii(bytes, 0, 4) == "FORM") {
    const std::string formType = ascii(bytes, 8, 12);
    if (formType == "AIFF" || formType == "AIFC") return "audio/aiff";
  }
  if (startsWith(bytes, {0x25, 0x50, 0x44, 0x46})) return "application/pdf";
  if (bytes.size() >= 12 && ascii(bytes, 4, 8) == "ftyp") {
    const std::string brand = ascii(bytes, 8, 12);
    const uint32_t boxSize = (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
                             (static_cast<uint32_t>(bytes[2]) << 8) | static_cast<uint32_t>(bytes[3]);
    const size_t boxEnd = std::min<size_t>(boxSize, bytes.size());
    std::vector<std::string> compatible;
    const size_t count = boxEnd > 16 ? (boxEnd - 16) / 4 : 0;
    for (size_t index = 0; index < count; ++index) compatible.push_back(ascii(bytes, 16 + index * 4, 20 + index * 4));
    const bool generic = brand == "mif1" || brand == "msf1";
    const bool hasAvif = std::find(compatible.begin(), compatible.end(), "avif") != compatible.end() ||
                         std::find(compatible.begin(), compatible.end(), "avis") != compatible.end();
    if (brand == "avif" || brand == "avis" || (generic && hasAvif)) return "image/avif";
    if (generic || brand == "heic" || brand == "heix" || brand == "hevc" || brand == "hevx") return "image/heic";
    if (brand == "qt  ") return "video/quicktime";
    if (brand == "M4A ") return "audio/mp4";
    return "video/mp4";
  }
  // EBML header; its DocType element names WebM or Matroska.
  if (startsWith(bytes, {0x1a, 0x45, 0xdf, 0xa3})) {
    return ascii(bytes, 4, 64).find("\x42\x82\x88matroska") == std::string::npos ? "video/webm"
                                                                                : "video/x-matroska";
  }
  // ID3v2 tag: "ID3" and a major version of 2 to 4. Upstream reads
  // `bytes[3]`, which is `undefined` past the end and fails the range check.
  if (startsWith(bytes, {0x49, 0x44, 0x33}) && bytes.size() >= 4 && bytes[3] >= 2 && bytes[3] <= 4) return "audio/mpeg";
  if (bytes.size() >= 3 && bytes[0] == 0xff) {
    // AAC ADTS: a 12-bit sync and layer bits `00`.
    if ((bytes[1] & 0xf6) == 0xf0) return "audio/aac";
    // MPEG audio Layer II or III frame.
    const int layer = (bytes[1] >> 1) & 0x03;
    if ((bytes[1] & 0xe0) == 0xe0 && ((bytes[1] >> 3) & 0x03) != 1 && (layer == 1 || layer == 2) &&
        bytes[2] >> 4 != 0x0f && ((bytes[2] >> 2) & 0x03) != 0x03) {
      return "audio/mpeg";
    }
  }
  // An Ogg page; a Theora identification header in the first packet marks video.
  if (startsWith(bytes, {0x4f, 0x67, 0x67, 0x53, 0x00})) {
    return ascii(bytes, 28, 35) == "\x80theora" ? "video/ogg" : "audio/ogg";
  }
  if (startsWith(bytes, {0x66, 0x4c, 0x61, 0x43})) return "audio/flac";
  return std::nullopt;
}

std::optional<std::string> fileMediaType(const std::vector<uint8_t> &bytes, std::string_view path) {
  const auto detected = detectMediaType(bytes);
  return detected ? detected : extensionMediaType(path);
}

std::optional<std::string> mediaTypeExtension(std::string_view mediaType) {
  const size_t semicolon = mediaType.find(';');
  std::string type(mediaType.substr(0, semicolon));
  while (!type.empty() && std::isspace(static_cast<unsigned char>(type.back())) != 0) type.pop_back();
  while (!type.empty() && std::isspace(static_cast<unsigned char>(type.front())) != 0) type.erase(type.begin());
  type = lower(std::move(type));
  const auto alias = extensionAliases().find(type);
  if (alias != extensionAliases().end()) return alias->second;
  for (const auto &[extension, known] : extensions()) {
    if (known == type) return extension;
  }
  return std::nullopt;
}

}  // namespace lazycode::ai::utils::media_type
