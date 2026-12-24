#include "ai/embedding_client.hpp"

#include <algorithm>
#include <asio/experimental/parallel_group.hpp>
#include <exception>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ai/loop.hpp"
#include "ai/route/media.hpp"

namespace lazycode::ai::embedding_client {

namespace {

using Outcome = lazycode::Result<embedding::Response, schema::AIError>;
using ResponseResult = lazycode::Result<embedding::Response, schema::AIError>;

schema::AIError countError(const std::string &route, std::size_t expected, std::size_t actual) {
  schema::InvalidOutput reason;
  reason.route = route;
  reason.message = "Expected " + std::to_string(expected) + " embeddings, got " + std::to_string(actual);
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

embedding::Response joinParts(const std::vector<embedding::Response> &parts) {
  embedding::Response out;
  for (const auto &part : parts) {
    for (const auto &vector : part.embeddings) out.embeddings.push_back(vector);
  }
  bool everyUsage = true;
  for (const auto &part : parts) everyUsage = everyUsage && part.usage.has_value();
  if (everyUsage) {
    std::optional<schema::Usage> total;
    for (const auto &part : parts) total = loop::addUsage(total, part.usage);
    out.usage = total;
  }
  std::set<std::string> keys;
  for (const auto &part : parts) {
    if (!part.native || !part.native->is_object()) continue;
    for (const auto &[key, value] : part.native->items()) keys.insert(key);
  }
  if (!keys.empty()) {
    lazycode::schema::Json native = lazycode::schema::Json::object();
    for (const auto &key : keys) {
      lazycode::schema::Json responses = lazycode::schema::Json::array();
      for (const auto &part : parts) {
        if (part.native && part.native->is_object()) {
          const auto found = part.native->find(key);
          if (found != part.native->end()) {
            responses.push_back(*found);
            continue;
          }
        }
        responses.push_back(lazycode::schema::Json::object());
      }
      native[key] = lazycode::schema::Json{{"responses", std::move(responses)}};
    }
    out.native = std::move(native);
  }
  return out;
}

}  // namespace

Interface make(route::executor::Execute execute) {
  Interface interface;
  interface.generate =
      [execute = std::move(execute)](const embedding::Request &request) -> asio::awaitable<ResponseResult> {
    const api::EmbeddingApi *apiValue = nullptr;
    if (request.model.deployment) apiValue = std::get_if<api::EmbeddingApi>(&request.model.deployment->api);
    if (apiValue == nullptr) {
      schema::InvalidRequest reason;
      reason.message = "Embedding requests need an embedding model";
      co_return ResponseResult::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
    auto routeResult = route::media::inlineRouteOf(request.model, *apiValue, request.apiKey);
    if (!routeResult) co_return ResponseResult::err(routeResult.error());
    const auto &route = routeResult.value();
    const auto limit = api::maxValues(apiValue->maxValues, request.model.id);
    const bool split = limit && *limit > 0 && request.values.size() > *limit;
    if (!split) {
      auto response = co_await route.generate(request, execute);
      if (!response) co_return response;
      if (response.value().embeddings.size() != request.values.size())
        co_return ResponseResult::err(
            countError(route.id, request.values.size(), response.value().embeddings.size()));
      co_return response;
    }
    // Upstream sends chunks a few at a time and joins them in input order; a
    // failing chunk still lets the other launched chunks reach the host.
    constexpr std::size_t CONCURRENCY = 4;
    std::vector<embedding::Response> parts;
    parts.reserve((request.values.size() + *limit - 1) / *limit);
    const auto executor = co_await asio::this_coro::executor;
    for (std::size_t batch = 0; batch < request.values.size(); batch += *limit * CONCURRENCY) {
      std::vector<embedding::Request> chunkRequests;
      for (std::size_t start = batch; start < request.values.size() && start < batch + *limit * CONCURRENCY;
           start += *limit) {
        const std::size_t end = std::min(request.values.size(), start + *limit);
        embedding::Request part = request;
        part.values.assign(request.values.begin() + static_cast<std::ptrdiff_t>(start),
                           request.values.begin() + static_cast<std::ptrdiff_t>(end));
        chunkRequests.push_back(std::move(part));
      }
      using Operation = decltype(asio::co_spawn(
          executor, route.generate(std::declval<const embedding::Request &>(), execute), asio::deferred));
      std::vector<Operation> operations;
      operations.reserve(chunkRequests.size());
      for (const auto &part : chunkRequests)
        operations.push_back(asio::co_spawn(executor, route.generate(part, execute), asio::deferred));
      auto group = asio::experimental::make_parallel_group(std::move(operations));
      auto results = co_await group.async_wait(asio::experimental::wait_for_all(), asio::deferred);
      auto &outcomes = std::get<2>(results);
      auto &exceptions = std::get<1>(results);
      for (std::size_t index = 0; index < outcomes.size(); ++index) {
        if (exceptions[index]) std::rethrow_exception(exceptions[index]);
        if (!outcomes[index]) co_return ResponseResult::err(outcomes[index].error());
        parts.push_back(std::move(outcomes[index]).value());
      }
    }
    embedding::Response joined = joinParts(parts);
    if (joined.embeddings.size() != request.values.size())
      co_return ResponseResult::err(countError(route.id, request.values.size(), joined.embeddings.size()));
    co_return ResponseResult::ok(std::move(joined));
  };
  return interface;
}

asio::awaitable<ResponseResult> generate(const Interface &interface, const embedding::RequestInput &input) {
  try {
    auto parsed = embedding::parse(embedding::request(input));
    if (!parsed) co_return ResponseResult::err(parsed.error());
    co_return co_await interface.generate(parsed.value());
  } catch (const schema::AIError &error) {
    co_return ResponseResult::err(error);
  } catch (const std::exception &error) {
    schema::InvalidRequest reason;
    reason.message = error.what();
    reason.cause = schema::Defect{"Error", error.what(), std::nullopt};
    co_return ResponseResult::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
  }
}

asio::awaitable<ResponseResult> generate(const Interface &interface, const embedding::Request &input) {
  auto parsed = embedding::parse(input);
  if (!parsed) co_return ResponseResult::err(parsed.error());
  co_return co_await interface.generate(parsed.value());
}

}  // namespace lazycode::ai::embedding_client
