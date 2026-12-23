#include "util/no_timeout_fetch.hpp"

namespace lazycode::util {

asio::awaitable<Result<platform::HttpResponse, std::string>> noTimeoutFetch(
    platform::HttpClient &client, std::string url, FetchInit init) {
  platform::HttpRequest request;
  request.method = init.method;
  request.url = url;
  request.headers = init.headers;
  request.body = init.body;
  // No timeout is set: that is the whole point of this entry point.
  platform::HttpOptions options;
  options.signal = init.signal;
  co_return co_await client.execute(request, options);
}

}  // namespace lazycode::util
