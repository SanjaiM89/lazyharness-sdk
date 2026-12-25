#pragma once

#include <cstddef>
#include <string>

#include "ai/api.hpp"
#include "ai/route/media.hpp"

// Google's Gemini API `batchEmbedContents`: every value is one request content
// and gets its own vector, with request options merged into each request.
namespace lazycode::ai::protocols::google_embed_content {

inline constexpr const char *DEFAULT_BASE_URL = "https://generativelanguage.googleapis.com/v1beta";
// `batchEmbedContents` takes at most 100 requests.
inline constexpr std::size_t MAX_BATCH = 100;

// A task type string; known values document autocomplete and any string is
// accepted at runtime.
using TaskType = std::string;

route::media::EmbeddingProtocol protocol();

// The built-in embedding API record any host binds with its own URL and auth.
api::EmbeddingApi api();

}  // namespace lazycode::ai::protocols::google_embed_content
