#include "protocol/groups/media.hpp"

#include <cctype>

namespace lazycode::protocol::groups {

bool isMediaHash(std::string_view value) {
  if (value.size() != 64) return false;
  for (const char c : value) {
    if (std::isdigit(static_cast<unsigned char>(c)) == 0 &&
        (c < 'a' || c > 'f'))
      return false;
  }
  return true;
}

Route mediaGetEndpoint() {
  return Route{
      .method = Method::get,
      .path = "/api/experimental/media/:hash",
      .operationId = "experimental.media.get",
      .summary = "Read media blob",
      .description = "Read a content-addressed media blob by SHA-256 hash with immutable Cache-Control, ETag, "
                     "and 304 Not Modified support. Only blobs a stored message or inbox item still references "
                     "are served. Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .params = {{"hash", "MediaHash"}},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = {"FileNotFoundError", "InvalidRequestError"},
  };
}

}  // namespace lazycode::protocol::groups
