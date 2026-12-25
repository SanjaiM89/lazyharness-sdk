#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>

#include "util/result.hpp"

namespace lazycode::util::http_body {

struct Response {
  // The raw content-length header, when present.
  std::optional<std::string> contentLength;
  // Pulls the next body chunk; nullopt at end of stream.
  std::function<std::optional<std::string>()> nextChunk;
};

// Collects a response body up to `maximumBytes`. Exceeding either the declared
// content length or the streamed byte count fails with tooLarge(). A declared
// length that is not a non-negative safe integer is ignored.
Result<std::string, std::string> collectBoundedResponseBody(const Response &response, size_t maximumBytes,
                                                             const std::function<std::string()> &tooLarge);

}  // namespace lazycode::util::http_body
