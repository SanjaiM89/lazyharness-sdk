#pragma once

#include <map>
#include <string>

namespace lazycode::server {

inline constexpr const char *CAPABILITIES_HEADER = "x-opencode-capabilities";
inline constexpr const char *MEDIA_URI_CAPABILITY = "experimental-media-uri";

// Whether the client opted into `media:` refs. Headers are expected to have
// lower-case names (HTTP header lookup is case-insensitive in practice; the
// caller normalizes).
bool wantsMediaRefs(const std::map<std::string, std::string> &headers);

}  // namespace lazycode::server
