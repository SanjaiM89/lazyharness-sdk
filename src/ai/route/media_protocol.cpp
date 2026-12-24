#include "ai/route/media_protocol.hpp"

#include <map>
#include <utility>

#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::route::media_protocol {

Identity identity(std::string id, std::string name, std::string provider) {
  Identity out;
  out.id = std::move(id);
  out.name = std::move(name);
  out.provider = std::move(provider);
  out.unsupported = [route = out.id, providerID = out.provider](const std::string &operation,
                                                              const std::string &message) {
    schema::Unsupported reason;
    reason.message = message;
    reason.operation = operation;
    reason.provider = providerID;
    reason.route = route;
    return schema::AIError{reason, std::nullopt};
  };
  return out;
}

asio::awaitable<lazycode::Result<TextOutput, schema::AIError>> text(const Identity &identity,
                                                                     executor::HttpResponse &response) {
  using Outcome = lazycode::Result<TextOutput, schema::AIError>;
  schema::HttpContext http = executor::responseHttp(response);
  auto bodyResult = co_await response.text();
  if (!bodyResult) co_return Outcome::err(std::move(bodyResult).error());
  std::string body = std::move(bodyResult).value();
  const auto code = utils::provider_codes::reportedCode(
      std::optional<std::string>(body), std::optional<std::map<std::string, std::string>>(http.headers));
  TextOutput out;
  out.body = body;
  out.http = http;
  out.code = code;
  out.invalid = [route = identity.id, body, http, code](const std::string &message,
                                                       std::optional<schema::Defect> cause) {
    schema::InvalidOutput reason;
    reason.route = route;
    reason.message = message;
    reason.body = body;
    reason.http = http;
    reason.cause = std::move(cause);
    reason.code = code;
    return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
  };
  co_return Outcome::ok(std::move(out));
}

}  // namespace lazycode::ai::route::media_protocol
