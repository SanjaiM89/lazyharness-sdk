#pragma once

#include <asio.hpp>

#include <functional>

#include "ai/embedding.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// The embedding client: a request executor to an embedding client that splits
// values by the API's maxValues and joins the parts.
namespace lazycode::ai::embedding_client {

struct Interface {
  std::function<asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>>(const embedding::Request &)>
      generate;
};

// The client over one request executor.
Interface make(route::executor::Execute execute);

// Normalize and validate `input`, then generate. Exceptions become typed
// InvalidRequest failures.
asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> generate(
    const Interface &interface, const embedding::RequestInput &input);

// Validate an already-built request, then generate.
asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> generate(
    const Interface &interface, const embedding::Request &input);

}  // namespace lazycode::ai::embedding_client
