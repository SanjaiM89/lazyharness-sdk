#include "ai/route/executor_service.hpp"

namespace lazycode::ai::route::executor {

asio::awaitable<lazycode::Result<std::string, schema::AIError>> HttpResponse::text() {
  auto collected = co_await lazycode::util::runCollect(stream);
  if (!collected) co_return lazycode::Result<std::string, schema::AIError>::err(std::move(collected).error());
  std::string out;
  for (auto &chunk : collected.value()) out += chunk;
  co_return lazycode::Result<std::string, schema::AIError>::ok(std::move(out));
}

std::optional<HttpMiddleware> composeMiddleware(const std::optional<HttpMiddleware> &outer,
                                                const std::optional<HttpMiddleware> &inner) {
  if (!outer) return inner;
  if (!inner) return outer;
  return HttpMiddleware([outerFn = *outer, innerFn = *inner](
                            const HttpRequest &request, const HttpHandler &handler) -> asio::awaitable<HandlerResult> {
    // The forwarded handler stays in this coroutine's frame across the await.
    const HttpHandler forwarded = [innerFn, handler](const HttpRequest &forwardedRequest) -> asio::awaitable<HandlerResult> {
      co_return co_await innerFn(forwardedRequest, handler);
    };
    co_return co_await outerFn(request, forwarded);
  });
}

std::map<std::string, std::string> headerDetails(const std::map<std::string, std::string> &headers) {
  return headers;
}

schema::HttpContext responseHttp(const HttpResponse &response) {
  return schema::HttpContext{response.request.url, response.status, headerDetails(response.headers)};
}

}  // namespace lazycode::ai::route::executor
