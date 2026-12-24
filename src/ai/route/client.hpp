#pragma once

#include <asio.hpp>

#include <functional>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/request.hpp"
#include "ai/route/transport/http.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// The request pipeline: merge a model's defaults under a request, apply the
// wire policies, build the protocol body, prepare the transport and run the
// framed response into provider-neutral stream events.
namespace lazycode::ai::route::client {

using Json = lazycode::schema::Json;
using EventStream = util::Stream<schema::StreamEvent, schema::AIError>;

// What one call may bring per execution.
struct ExecuteOptions {
  std::optional<executor::HttpMiddleware> http;
  std::optional<transport::WebSocketChannelExecutor> webSocket;
};

}  // namespace lazycode::ai::route::client

namespace lazycode::ai::api {

// A language API from one function (`Api.make`): normalizes the request and
// streams the function's events, sending its HTTP through `runtime`.
struct CustomRun {
  virtual ~CustomRun() = default;
  virtual lazycode::ai::route::client::EventStream run(
      const lazycode::ai::route::Request &request,
      const lazycode::ai::route::transport::TransportRuntime &runtime,
      const lazycode::ai::route::client::ExecuteOptions &options) const = 0;
};

}  // namespace lazycode::ai::api

namespace lazycode::ai::route::client {

// Options of a text call. The WebSocket channel executor is not exposed until
// the pool service is ported.
struct StreamOptions {
  std::optional<executor::HttpMiddleware> http;
};

// Text operations over a request executor; the AI service exposes them
// beside its media groups.
struct TextOperations {
  using StreamMethod = std::function<EventStream(const Request &, const StreamOptions &)>;
  using GenerateMethod = std::function<asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>>(
      const Request &, const StreamOptions &)>;
  StreamMethod stream;
  GenerateMethod generate;
};

// `provider/api`, the name errors give a model's API.
std::string label(const model::Model &model);

// The request with the model's options merged under the request's: transport
// settings merge by key, generation fields take the request's, `native`
// records deep-merge, and the sampling knobs the model marks unsupported are
// dropped.
Request resolveRequestOptions(const Request &request);

// resolveRequestOptions plus the wire policies: tool schema projection, tool
// update planning, cache markers and effort markers.
Request prepareRequest(const Request &request);

// A compiled request: the prepared request, its API, the protocol body (none
// for a custom API) and the prepared transport.
struct Compiled {
  Request request;
  api::LanguageApi api;
  std::optional<Json> body;
  std::optional<transport::HttpPrepared<std::string>> prepared;
};

// Prepares `request` for its model's transport.
asio::awaitable<lazycode::Result<Compiled, schema::AIError>> compile(
    const Request &request, const ExecuteOptions &options = {});

// The projection the upstream `compileRequest` testing helper returns.
struct CompiledRequest {
  std::string api;
  std::string protocol;
  model::Model model;
  std::optional<Json> body;
  std::string transport;
};

asio::awaitable<lazycode::Result<CompiledRequest, schema::AIError>> compileRequest(const Request &request);

// Runs a prepared request through `api`'s transport and decodes its stream
// with the API's protocol.
EventStream streamPrepared(const api::LanguageApi &api,
                           const std::optional<transport::HttpPrepared<std::string>> &prepared,
                           const Request &request, const transport::TransportRuntime &runtime,
                           const ExecuteOptions &options = {});

// Compiles `request` lazily on first pull and streams its events, pricing
// usage against the model's cost table when no reported charge is present.
EventStream streamRequestWith(const transport::TransportRuntime &runtime, const Request &request,
                              const StreamOptions &options = {});

// Folds `stream` into one response, attaching partial output to failures.
asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> generateWith(
    std::function<EventStream(const Request &, const StreamOptions &)> stream, Request request,
    StreamOptions options = {});

// Stream and generate over a request executor.
TextOperations textOperations(const executor::Interface &executor);

}  // namespace lazycode::ai::route::client
