#pragma once

#include "ai/route/request.hpp"

namespace lazycode::test {

// LLMRequest has no field-wise equality of its own: `a == b` would resolve to
// the inherited GenerationOptionsFields comparison and ignore everything else.
// This compares every field the request carries; models compare by identity
// facts (the API records hold functions).
inline bool sameRequest(const ai::route::Request &a, const ai::route::Request &b) {
  return a.model.id == b.model.id && a.model.provider == b.model.provider && a.model.kind == b.model.kind &&
         a.system == b.system && a.messages == b.messages && a.tools == b.tools &&
         a.toolChoice == b.toolChoice && a.cache == b.cache && a.affinity == b.affinity &&
         a.includeRaw == b.includeRaw && a.native == b.native && a.http == b.http && a.apiKey == b.apiKey &&
         static_cast<const ai::schema::GenerationOptionsFields &>(a) ==
             static_cast<const ai::schema::GenerationOptionsFields &>(b);
}

}  // namespace lazycode::test
