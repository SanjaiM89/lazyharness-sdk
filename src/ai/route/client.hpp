#pragma once

#include <asio.hpp>

#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/request.hpp"
#include "ai/route/transport/http.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// The request pipeline: merge a model's defaults under a request, apply the
// wire policies, build the protocol body and prepare the transport. The
// streaming runtime that executes it arrives with the AI service.
namespace lazycode::ai::route::client {

using Json = lazycode::schema::Json;

// What one call may bring per execution.
struct ExecuteOptions {
  std::optional<executor::HttpMiddleware> http;
  std::optional<transport::WebSocketChannelExecutor> webSocket;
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

}  // namespace lazycode::ai::route::client
