#include "ai/api_make.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/protocols/shared.hpp"
#include "ai/route/credential.hpp"
#include "ai/route/send.hpp"

namespace lazycode::ai::api_make {
namespace {

using namespace lazycode::ai::schema;

// Flatten tool namespaces and deliver chronological system messages as
// `<system-update>` user text in place, keeping the last text part's cache.
Request normalize(Request request) {
  Request flat = protocols::shared::flattenRequest(std::move(request));
  for (auto &message : flat.messages) {
    const auto *system = std::get_if<SystemMessage>(&message);
    if (system == nullptr) continue;
    std::vector<std::string> texts;
    std::optional<CacheHint> cache;
    for (const auto &part : system->content) {
      const auto *text = std::get_if<TextPart>(&part);
      if (text == nullptr) continue;
      texts.push_back(text->text);
      cache = text->cache;
    }
    UserMessage user;
    user.id = system->id;
    user.content.push_back(TextPart{protocols::shared::wrapSystemUpdate(texts), cache, std::nullopt});
    message = std::move(user);
  }
  return flat;
}

class CustomRunImpl final : public api::CustomRun {
 public:
  explicit CustomRunImpl(StreamFunction stream) : stream_(std::move(stream)) {}

  route::client::EventStream run(const Request &request,
                                 const route::transport::TransportRuntime &runtime,
                                 const route::client::ExecuteOptions &options) const override {
    std::optional<ApiKeyInput> key;
    if (request.apiKey) key = ApiKeyInput(*request.apiKey);
    auto resolved = route::credential::resolveApiKey(request.model.auth, key);
    if (!resolved) {
      auto error = std::move(resolved).error();
      return route::client::EventStream([error = std::move(error)]() mutable
                                            -> asio::awaitable<route::client::EventStream::Item> {
        co_return route::client::EventStream::Item::err(error);
      });
    }
    const route::executor::Execute execute = route::send::execute(runtime.http.execute, request.http);
    const route::executor::HttpMiddleware middleware =
        options.http.value_or(route::executor::HttpMiddleware{});
    Context context;
    context.apiKey = std::move(resolved).value();
    context.send = [execute, middleware](const HttpRequest &httpRequest)
        -> asio::awaitable<lazycode::Result<HttpResponse, AIError>> {
      co_return co_await execute(httpRequest, middleware, route::executor::ExecuteOptions{});
    };
    return stream_(normalize(request), context);
  }

 private:
  StreamFunction stream_;
};

}  // namespace

api::LanguageApi make(std::string name, StreamFunction stream) {
  api::LanguageApi out;
  out.name = std::move(name);
  out.kind = api::Kind::language;
  out.run = std::make_shared<CustomRunImpl>(std::move(stream));
  return out;
}

}  // namespace lazycode::ai::api_make
