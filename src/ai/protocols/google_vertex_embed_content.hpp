#pragma once

#include "ai/api.hpp"
#include "ai/route/media.hpp"

// Vertex `embedContent`: one content per request, with options collected
// under `embedContentConfig`.
namespace lazycode::ai::protocols::google_vertex_embed_content {

route::media::EmbeddingProtocol protocol();

// The built-in embedding API any host binds with its own URL and auth; it
// embeds one value per request.
api::EmbeddingApi api();

}  // namespace lazycode::ai::protocols::google_vertex_embed_content
