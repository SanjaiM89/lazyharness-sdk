#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>

#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/stream.hpp"

namespace lazycode::ai::route::framing {

// Raw response bytes: chunks of a UTF-8 body, or binary frames.
using ByteStream = util::Stream<std::string, schema::AIError>;

// Decodes a streaming HTTP response body into provider-protocol frames.
// `body` exposes the original wire representation when framing transforms
// the provider payload; `raw` is the provider value for a `raw` event.
template <class Frame>
struct Definition {
  std::function<util::Stream<Frame, schema::AIError>(ByteStream)> frame;
  std::function<std::optional<std::string>(const Frame &)> body;
  std::function<lazycode::schema::Json(const Frame &)> raw;
};

// Server-Sent Events: emits the data payload of each dispatched event,
// optionally filtered to `events`. `[DONE]` is dropped unless `includeDone`
// is set or a filtered non-message event carries it.
util::Stream<std::string, schema::AIError> sseFraming(
    ByteStream bytes, const std::optional<std::set<std::string>> &events = std::nullopt, bool includeDone = false);

// Server-Sent Events framing, used by every JSON-streaming HTTP provider.
extern const Definition<std::string> sse;

// SSE framing that retains the conventional `[DONE]` sentinel.
Definition<std::string> sseWithDone();

// SSE framing restricted to protocol-recognized event names.
Definition<std::string> sseEvents(std::set<std::string> events);

// Newline-delimited JSON.
extern const Definition<std::string> lines;

// The whole body as one frame.
extern const Definition<std::string> document;

}  // namespace lazycode::ai::route::framing
