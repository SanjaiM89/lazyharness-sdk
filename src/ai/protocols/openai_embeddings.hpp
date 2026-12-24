#pragma once

#include <string>

#include "ai/api.hpp"
#include "ai/route/media.hpp"

// OpenAI's Embeddings protocol: request lowering from embedding inputs and
// response decoding into vectors, usage and native metadata.
namespace lazycode::ai::protocols::openai_embeddings {

inline constexpr const char *DEFAULT_BASE_URL = "https://api.openai.com/v1";
inline constexpr const char *PATH = "/embeddings";

route::media::EmbeddingProtocol protocol();

// The built-in embedding API record any host binds with its own URL and auth.
api::EmbeddingApi api();

}  // namespace lazycode::ai::protocols::openai_embeddings
