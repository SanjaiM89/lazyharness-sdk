#pragma once

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <asio.hpp>

#include "ai/protocols/shared.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/tool_updates.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// The semantic API contract of one model server family: how a common
// LLMRequest becomes a provider-native body and how the streaming response
// decodes back into common StreamEvents. A Protocol is not a deployment; the
// URL, headers and auth belong to the provider's Api.
//
// Upstream's LLMRequest is generic over its model type, so the C++ contract
// adds `Request` as a type parameter.
namespace lazycode::ai::route::protocol {

using Json = lazycode::schema::Json;

template <class T>
using Effect = asio::awaitable<lazycode::Result<T, schema::AIError>>;

template <class Body, class Request>
struct ProtocolBody {
  std::function<Effect<Body>(const Request &)> from;
  // The builder before `make` wrapped it in request flattening, when it did.
  std::function<Effect<Body>(const Request &)> raw;
};

template <class Frame, class Event, class State, class Request>
struct ProtocolStream {
  // One transport frame decoded into a provider event.
  std::function<lazycode::Result<Event, schema::AIError>(const Frame &)> event;
  // Initial parser state, once per response with the resolved request.
  std::function<State(const Request &)> initial;
  // One event into emitted StreamEvents plus the next state.
  std::function<Effect<std::pair<State, std::vector<schema::StreamEvent>>>(State, const Event &)> step;
  // Request-completion signal for transports that do not end naturally.
  std::function<bool(const Event &)> terminal;
  // Effectful flush emitted when the framed stream ends.
  std::function<Effect<std::vector<schema::StreamEvent>>(const State &)> onHalt;
};

template <class Body, class Frame, class Event, class State, class Request>
struct Protocol {
  schema::ProtocolID id;
  ProtocolBody<Body, Request> body;
  ProtocolStream<Frame, Event, State, Request> stream;
  // Whether `body.from` lowers Message.effort markers.
  std::function<bool(const Request &)> supportsEffortUpdates;
  // Tool changes `body.from` can send in place of Message.tools markers.
  std::optional<ToolUpdateEncoding> toolUpdates;
  // Whether `body.from` sends async tools and running results.
  bool asyncTools = false;
  // Whether `body.from` sends tool namespaces natively.
  bool namespaces = false;
  // Tool schema sanitizer for every model on this protocol unless the model's
  // compatibility sets one.
  std::optional<schema::LanguageModelSanitizerCompatibility> sanitizer;
  // The `native` keys this API types; every other key is sent as written.
  std::vector<std::string> nativeKeys;
  // The body field unknown `native` keys merge into, instead of the top level.
  std::optional<std::string> nativeField;
};

// Wraps `body.from` so it sees the request flattened, unless the protocol
// sends namespaces natively.
template <class Body, class Frame, class Event, class State, class Request>
Protocol<Body, Frame, Event, State, Request> make(Protocol<Body, Frame, Event, State, Request> input) {
  if (input.namespaces) return input;
  const auto raw = input.body.raw ? input.body.raw : input.body.from;
  input.body = ProtocolBody<Body, Request>{
      // A coroutine owns the flattened request: arguments to a lazy coroutine
      // by reference must outlive it.
      .from = [raw](const Request &request) -> Effect<Body> {
        Request flat = protocols::shared::flattenRequest(request);
        co_return co_await raw(flat);
      },
      .raw = raw,
  };
  return input;
}

// What `extend` changes on a protocol. `from` receives the base builder with
// the request un-flattened. The final three parameters are the derived
// protocol's types, defaulting to the inner protocol's.
template <class InnerBody, class Frame, class InnerEvent, class InnerState, class Request,
          class Body = InnerBody, class Event = InnerEvent, class State = InnerState>
struct ExtendPatch {
  std::optional<schema::ProtocolID> id;
  std::vector<std::string> nativeKeys;
  std::function<Effect<Body>(const Request &, const std::function<Effect<InnerBody>(const Request &)> &)> from;
  std::optional<ProtocolStream<Frame, Event, State, Request>> stream;
};

// Derives a protocol from an existing one: forwards every capability flag,
// appends nativeKeys, and flattens tool namespaces at most once.
template <class InnerBody, class Frame, class InnerEvent, class InnerState, class Request,
          class Body = InnerBody, class Event = InnerEvent, class State = InnerState>
Protocol<Body, Frame, Event, State, Request>
extend(const Protocol<InnerBody, Frame, InnerEvent, InnerState, Request> &inner,
       const ExtendPatch<InnerBody, Frame, InnerEvent, InnerState, Request, Body, Event, State> &patch) {
  const auto base = inner.body.raw ? inner.body.raw : inner.body.from;
  Protocol<Body, Frame, Event, State, Request> next;
  next.id = patch.id ? *patch.id : inner.id;
  next.nativeKeys = inner.nativeKeys;
  next.nativeKeys.insert(next.nativeKeys.end(), patch.nativeKeys.begin(), patch.nativeKeys.end());
  next.supportsEffortUpdates = inner.supportsEffortUpdates;
  next.toolUpdates = inner.toolUpdates;
  next.asyncTools = inner.asyncTools;
  next.namespaces = inner.namespaces;
  next.sanitizer = inner.sanitizer;
  next.nativeField = inner.nativeField;
  ProtocolBody<Body, Request> body;
  if (patch.from) {
    body.from = [fn = patch.from, base](const Request &request) -> Effect<Body> {
      co_return co_await fn(request, base);
    };
  } else if constexpr (std::is_same_v<Body, InnerBody>) {
    body.from = base;
  } else {
    static_assert(sizeof(Body) == 0, "extend requires `from` when changing the body type");
  }
  next.body = std::move(body);
  if (patch.stream) {
    next.stream = *patch.stream;
  } else if constexpr (std::is_same_v<Event, InnerEvent> && std::is_same_v<State, InnerState>) {
    next.stream = inner.stream;
  }
  return make(next);
}

// `body` with the request's unknown `native` keys merged under it: a field
// `body.from` mapped wins a collision. JSON bodies are objects; other body
// types handle unknown keys where they are built.
template <class ProtocolT, class Request>
Json withNative(const ProtocolT &protocol, const Request &request, Json body) {
  Json unknown = Json::object();
  if (request.native.has_value() && request.native->is_object()) {
    for (const auto &[key, value] : request.native->items()) {
      if (std::find(protocol.nativeKeys.begin(), protocol.nativeKeys.end(), key) != protocol.nativeKeys.end()) continue;
      unknown[key] = value;
    }
  }
  if (unknown.empty()) return body;
  if (!protocol.nativeField) return schema::mergeJsonRecords({std::optional<Json>(unknown), std::optional<Json>(body)}).value_or(Json::object());
  Json record = body.is_object() ? body : Json::object();
  const Json field = record.contains(*protocol.nativeField) ? record[*protocol.nativeField] : Json();
  record[*protocol.nativeField] = schema::mergeJsonRecords({std::optional<Json>(unknown), std::optional<Json>(field)}).value_or(Json::object());
  return record;
}

// A JSON-text frame decoded into `T`, with decode failures as AI errors.
template <class T>
std::function<lazycode::Result<T, schema::AIError>(const std::string &)> jsonEvent(const std::string &route = "") {
  return [route](const std::string &frame) -> lazycode::Result<T, schema::AIError> {
    auto parsed = protocols::shared::parseJson(route, frame, "Invalid JSON");
    if (!parsed) return lazycode::Result<T, schema::AIError>::err(parsed.error());
    auto decoded = lazycode::schema::decode<T>(parsed.value());
    if (!decoded) {
      return lazycode::Result<T, schema::AIError>::err(protocols::shared::eventError(route, "Invalid event", frame));
    }
    return lazycode::Result<T, schema::AIError>::ok(std::move(decoded).value());
  };
}

}  // namespace lazycode::ai::route::protocol
