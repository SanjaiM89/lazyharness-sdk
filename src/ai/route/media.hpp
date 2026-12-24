#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/embedding.hpp"
#include "ai/model.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/executor.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Media routes: one protocol body and endpoint composed with auth into a
// runnable route, plus the embedding route composed for an embedding model.
namespace lazycode::ai::route::media {

using Json = lazycode::schema::Json;

// One request body sent to a media host: a JSON object plus query parameters
// appended before the model and caller overlays.
struct Body {
  Json value = Json::object();
  std::map<std::string, endpoint::QueryValues> query;
};

// What a response decoder sees: the normalized request and the body sent.
template <class Request>
struct DecodeContext {
  Request request;
  Body body;
};

// One embedding host's protocol: request lowering and response decoding.
struct EmbeddingProtocol {
  std::string id;
  std::string name;
  std::string provider;
  // Request fields this protocol cannot lower; the route rejects them first.
  std::vector<std::string> unsupported;
  std::function<asio::awaitable<lazycode::Result<Body, schema::AIError>>(const embedding::Request &)> from;
  std::function<asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>>(
      executor::HttpResponse &, const DecodeContext<embedding::Request> &)>
      decode;
};

// One composed embedding route: the request goes to this route's endpoint and
// auth, then its protocol decodes the response.
struct EmbeddingRoute {
  std::string id;
  std::string provider;
  std::string protocol;
  std::function<asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>>(
      const embedding::Request &, const executor::Execute &)>
      generate;
};

// The `native` namespace a model's API emits and reads: its API's metadata
// key, else the model's provider.
std::string metadataKey(const model::Model &model);

// The name of the API behind a model, as errors and Unsupported messages show it.
std::string apiName(const model::Model &model);

// The inline route an embedding model runs on: the API's protocol at its path
// and host, with its auth. The API's name and the model's provider replace the
// protocol's so errors name this host.
lazycode::Result<EmbeddingRoute, schema::AIError> inlineRouteOf(
    const model::Model &model, const api::EmbeddingApi &api,
    const std::optional<ApiKeyInput> &apiKey = std::nullopt);

}  // namespace lazycode::ai::route::media

namespace lazycode::ai::api {

// The protocol and endpoint behind a built-in embedding API.
struct EmbeddingWire {
  lazycode::ai::route::media::EmbeddingProtocol protocol;
  lazycode::ai::route::endpoint::EndpointPart<lazycode::ai::route::media::Body,
                                               lazycode::ai::embedding::Request>
      path;
};

}  // namespace lazycode::ai::api
