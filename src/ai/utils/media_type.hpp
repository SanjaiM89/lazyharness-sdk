#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::ai::utils::media_type {

// Sniff a media type from leading magic bytes; nullopt when unknown.
std::optional<std::string> detectMediaType(const std::vector<uint8_t> &bytes);

// Media type of a file's contents: sniffed magic bytes, then the path's
// extension.
std::optional<std::string> fileMediaType(const std::vector<uint8_t> &bytes, std::string_view path);

// The usual file extension for a media type, if one is known.
std::optional<std::string> mediaTypeExtension(std::string_view mediaType);

}  // namespace lazycode::ai::utils::media_type
