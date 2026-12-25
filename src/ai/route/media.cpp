#include "ai/route/media.hpp"

#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/route/credential.hpp"
#include "ai/route/send.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/sanitize.hpp"

namespace lazycode::ai::route::media {

namespace {

const api::Host *hostOf(const model::Model &model) {
  if (!model.deployment) return nullptr;
  return std::visit([](const auto &item) -> const api::Host * { return &item.host; }, model.deployment->api);
}

schema::TimeoutValue sanitizeTimeoutValue(const schema::TimeoutValue &value) {
  if (const auto *text = std::get_if<std::string>(&value)) return utils::sanitizeSurrogates(*text);
  return value;
}

schema::RequestTimeout sanitizeTimeout(const schema::RequestTimeout &value) {
  if (const auto *text = std::get_if<std::string>(&value)) return utils::sanitizeSurrogates(*text);
  if (const auto *config = std::get_if<schema::TimeoutConfig>(&value)) {
    schema::TimeoutConfig out = *config;
    if (out.total) out.total = sanitizeTimeoutValue(*out.total);
    if (out.headers) out.headers = sanitizeTimeoutValue(*out.headers);
    if (out.chunk) out.chunk = sanitizeTimeoutValue(*out.chunk);
    return out;
  }
  return value;
}

std::map<std::string, std::string> sanitizeRecord(const std::map<std::string, std::string> &value) {
  std::map<std::string, std::string> out;
  for (const auto &[key, item] : value) out[utils::sanitizeSurrogates(key)] = utils::sanitizeSurrogates(item);
  return out;
}

schema::RequestHttpOptions sanitizeHttp(const schema::HttpOptions &input) {
  schema::RequestHttpOptions out;
  auto &base = static_cast<schema::HttpOptions &>(out);
  if (input.headers) base.headers = sanitizeRecord(*input.headers);
  if (input.timeout) base.timeout = sanitizeTimeout(*input.timeout);
  if (input.query) base.query = sanitizeRecord(*input.query);
  if (input.body) base.body = utils::sanitizeSurrogates(*input.body);
  base.encoding = input.encoding;
  if (input.tls) {
    schema::ClientTls tls = *input.tls;
    tls.cert = utils::sanitizeSurrogates(tls.cert);
    tls.key = utils::sanitizeSurrogates(tls.key);
    if (tls.passphrase) tls.passphrase = utils::sanitizeSurrogates(*tls.passphrase);
    base.tls = std::move(tls);
  }
  return out;
}

// `sanitizeSurrogates({ ...request, http, native })` with the model restored.
embedding::Request sanitizeRequest(const embedding::Request &input, const std::optional<schema::HttpOptions> &http,
                                   const std::optional<schema::NativeOptions> &native) {
  embedding::Request out = input;
  for (auto &value : out.values) {
    if (auto *text = std::get_if<std::string>(&value)) *text = utils::sanitizeSurrogates(*text);
  }
  if (out.inputType) out.inputType = utils::sanitizeSurrogates(*out.inputType);
  if (out.apiKey) out.apiKey = utils::sanitizeSurrogates(*out.apiKey);
  if (native)
    out.native = utils::sanitizeSurrogates(*native);
  else
    out.native.reset();
  if (http)
    out.http = sanitizeHttp(*http);
  else
    out.http.reset();
  return out;
}

bool fieldPresent(const embedding::Request &request, const std::string &field) {
  if (field == "values") return !request.values.empty();
  if (field == "dimensions") return request.dimensions.has_value();
  if (field == "inputType") return request.inputType.has_value();
  if (field == "native") return request.native.has_value();
  if (field == "http") return request.http.has_value();
  if (field == "apiKey") return request.apiKey.has_value();
  if (field == "model") return true;
  return false;
}

std::string joinFields(const std::vector<std::string> &fields) {
  std::string out;
  for (size_t index = 0; index < fields.size(); ++index) {
    if (index > 0) out += ", ";
    out += fields[index];
  }
  return out;
}

}  // namespace

std::string metadataKey(const model::Model &model) {
  const api::Host *host = hostOf(model);
  if (host && host->metadataKey) return *host->metadataKey;
  return model.provider;
}

std::string apiName(const model::Model &model) {
  if (!model.deployment) return {};
  return std::visit([](const auto &item) -> std::string { return item.name; }, model.deployment->api);
}

lazycode::Result<EmbeddingRoute, schema::AIError> inlineRouteOf(const model::Model &model,
                                                                 const api::EmbeddingApi &apiValue,
                                                                 const std::optional<ApiKeyInput> &apiKey) {
  using Outcome = lazycode::Result<EmbeddingRoute, schema::AIError>;
  if (!apiValue.wire) {
    schema::Unsupported reason;
    reason.message = model.provider + "/" + apiValue.name + " has no embedding protocol";
    reason.operation = "embedding";
    reason.provider = model.provider;
    reason.route = apiValue.name;
    return Outcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
  }

  EmbeddingProtocol protocol = apiValue.wire->protocol;
  protocol.id = apiValue.name;
  protocol.provider = model.provider;

  endpoint::Definition<Body, embedding::Request> endpointDefinition;
  endpointDefinition.path = apiValue.wire->path;
  if (const auto base = api::baseURL(apiValue.host.baseURL, model.id))
    endpointDefinition.baseURL = endpoint::BaseURL(*base);

  const auth::Definition authorize = route::credential::resolve(apiValue.auth, model.auth, apiKey);
  const std::optional<api::StringRecord> headers = apiValue.headers;
  const std::optional<api::StringRecord> query = apiValue.query;

  EmbeddingRoute route;
  route.id = protocol.id;
  route.provider = protocol.provider;
  route.protocol = apiValue.name;
  route.generate = [protocol, endpointDefinition, authorize, headers, query](
                       const embedding::Request &request,
                       const executor::Execute &execute) -> asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> {
    using ResultOutcome = lazycode::Result<embedding::Response, schema::AIError>;

    // Common fields the protocol declared unsupported fail typed.
    std::vector<std::string> present;
    for (const auto &field : protocol.unsupported) {
      if (fieldPresent(request, field)) present.push_back(field);
    }
    if (!present.empty()) {
      schema::Unsupported reason;
      reason.operation = "media." + present.front();
      reason.provider = protocol.provider;
      reason.route = protocol.id;
      reason.message = protocol.provider + "/" + protocol.id + " does not support " + joinFields(present);
      co_return ResultOutcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }

    schema::HttpOptions routeHttp;
    if (headers) routeHttp.headers = *headers;
    if (query) routeHttp.query = *query;
    std::optional<schema::HttpOptions> modelHttp;
    std::optional<schema::NativeOptions> modelNative;
    if (request.model.deployment && request.model.deployment->options) {
      modelHttp = request.model.deployment->options->http;
      modelNative = request.model.deployment->options->native;
    }
    const std::vector<std::optional<schema::HttpOptions>> layers{
        routeHttp,
        modelHttp,
        request.http ? std::optional<schema::HttpOptions>(schema::HttpOptions(*request.http)) : std::nullopt,
    };
    const auto mergedHttp = schema::mergeTransport(layers).http;

    const auto native = schema::mergeNativeOptions({modelNative, request.native});
    const embedding::Request resolved = sanitizeRequest(request, mergedHttp, native);

    Headers initialHeaders;
    if (mergedHttp && mergedHttp->headers) initialHeaders = Headers(*mergedHttp->headers);

    auto madeBody = co_await protocol.from(resolved);
    if (!madeBody) co_return ResultOutcome::err(madeBody.error());
    Body body = std::move(madeBody).value();

    auto resolvedEndpoint = endpoint::resolve(endpointDefinition);
    if (!resolvedEndpoint) co_return ResultOutcome::err(resolvedEndpoint.error());
    auto rendered = endpoint::render(
        resolvedEndpoint.value(), endpoint::EndpointInput<Body, embedding::Request>{resolved, body});
    if (!rendered) co_return ResultOutcome::err(rendered.error());
    endpoint::URL url = rendered.value();
    url = endpoint::applyQuery(url, body.query);
    if (mergedHttp && mergedHttp->query) {
      std::map<std::string, endpoint::QueryValues> overlayQuery;
      for (const auto &[key, value] : *mergedHttp->query) overlayQuery[key] = value;
      url = endpoint::applyQuery(url, overlayQuery);
    }
    const std::string urlText = url.toString();

    const std::string bodyText = utils::json::encodeJson(body.value);
    const auto authorized = auth::toEffect(authorize)(
        auth::AuthInput{
            .http = mergedHttp ? std::optional<schema::HttpOptions>(schema::HttpOptions(*mergedHttp)) : std::nullopt,
            .method = "POST",
            .url = urlText,
            .body = bodyText,
            .headers = initialHeaders,
        });
    if (!authorized) co_return ResultOutcome::err(authorized.error());

    send::JsonRequestParts parts;
    parts.url = urlText;
    parts.jsonBody = body.value;
    parts.bodyText = bodyText;
    parts.headers = authorized.value();
    parts.encoding = mergedHttp ? mergedHttp->encoding : std::nullopt;
    const executor::HttpRequest httpRequest = send::jsonPost(parts);

    auto response = co_await send::run(execute, httpRequest, resolved.http);
    if (!response) co_return ResultOutcome::err(response.error());
    DecodeContext<embedding::Request> context{resolved, std::move(body)};
    co_return co_await protocol.decode(response.value(), context);
  };
  return Outcome::ok(std::move(route));
}

}  // namespace lazycode::ai::route::media
