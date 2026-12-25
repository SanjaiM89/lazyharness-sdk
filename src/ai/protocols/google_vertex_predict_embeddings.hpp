#pragma once

#include <cstddef>

#include "ai/api.hpp"
#include "ai/route/media.hpp"

// Vertex AI's `:predict` text embeddings: up to 250 text instances per
// request, with options attached to each instance or under `parameters`.
namespace lazycode::ai::protocols::google_vertex_predict_embeddings {

// `text-embedding-005` and `text-multilingual-embedding-002` take up to 250
// instances per request.
inline constexpr std::size_t MAX_INSTANCES = 250;

route::media::EmbeddingProtocol protocol();

// The built-in embedding API record any host binds with its own URL and auth.
api::EmbeddingApi api();

}  // namespace lazycode::ai::protocols::google_vertex_predict_embeddings
