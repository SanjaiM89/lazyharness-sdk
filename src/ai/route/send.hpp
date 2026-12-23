#pragma once

#include <functional>
#include <optional>
#include <string>

#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::ai::route::send {

using Json = lazycode::schema::Json;

// A prepared request body: the JSON to send and its encoded text.
struct BodyOverlay {
  Json jsonBody;
  std::string bodyText;

  bool operator==(const BodyOverlay &) const = default;
};

// The request body with `http.body` overlaid, like upstream: without an
// overlay the body is encoded as is; an overlay requires a JSON object body
// and deep-merges over it (the overlay wins). Upstream bodies are generic, the
// port keeps them as JSON records.
lazycode::Result<BodyOverlay, schema::AIError> bodyWithOverlay(
    const Json &body, const std::optional<Json> &overlay,
    const std::function<std::string(const Json &)> &encodeBody);

}  // namespace lazycode::ai::route::send
