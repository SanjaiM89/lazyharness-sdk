#include "ai/protocols/google_vertex_embed_content.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/embedding.hpp"
#include "ai/protocols/utils/gemini_embed_content.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/media_protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/utils/json.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::ai::protocols::google_vertex_embed_content {

namespace {

using Json = lazycode::schema::Json;
namespace gem = protocols::utils::gemini_embed_content;

constexpr const char *ID = "google-vertex-embed-content";
constexpr const char *NAME = "Google Vertex embedContent";

schema::Defect defect(const std::string &message) { return schema::Defect{"Error", message, std::nullopt}; }

asio::awaitable<lazycode::Result<route::media::Body, schema::AIError>> fromRequest(
    const embedding::Request &request) {
  using Outcome = lazycode::Result<route::media::Body, schema::AIError>;
  const Json fields = gem::config(request);
  Json content = Json::object();
  if (!request.values.empty()) {
    auto item = gem::content(NAME, request.values.front());
    if (!item) co_return Outcome::err(item.error());
    content = Json{{"parts", item.value().parts}};
  }
  Json base = Json::object();
  if (!request.values.empty()) base["content"] = std::move(content);
  if (fields.is_object() && !fields.empty()) base["embedContentConfig"] = fields;
  const std::vector<std::optional<Json>> layers{
      std::optional<Json>(std::move(base)),
      request.http && request.http->body ? std::optional<Json>(*request.http->body) : std::nullopt,
  };
  route::media::Body out;
  out.value = schema::mergeJsonRecords(layers).value_or(Json::object());
  co_return Outcome::ok(std::move(out));
}

asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> decode(
    route::executor::HttpResponse &response, const route::media::DecodeContext<embedding::Request> &context,
    const route::media_protocol::Identity &identity) {
  using Outcome = lazycode::Result<embedding::Response, schema::AIError>;
  auto textResult = co_await route::media_protocol::text(identity, response);
  if (!textResult) co_return Outcome::err(std::move(textResult).error());
  auto output = std::move(textResult).value();

  const auto invalid = [&output](const std::string &cause) {
    return output.invalid(std::string(NAME) + " returned an invalid response", defect(cause));
  };

  Json root;
  try {
    root = lazycode::ai::utils::json::decodeJson(output.body);
  } catch (const std::exception &error) {
    co_return Outcome::err(invalid(error.what()));
  }
  if (!root.is_object()) co_return Outcome::err(invalid("expected an object"));

  const auto embeddingValue = root.find("embedding");
  if (embeddingValue == root.end())
    co_return Outcome::err(invalid("expected \"embedding\" to be present"));
  gem::Values embeddingDecoded;
  try {
    embeddingDecoded = lazycode::schema::decodeValue<gem::Values>(*embeddingValue);
  } catch (const lazycode::schema::DecodeFailure &failure) {
    co_return Outcome::err(invalid(failure.what()));
  }

  std::optional<gem::UsageMetadata> metadata;
  if (const auto found = root.find("usageMetadata"); found != root.end()) {
    try {
      metadata = lazycode::schema::decodeValue<gem::UsageMetadata>(*found);
    } catch (const lazycode::schema::DecodeFailure &failure) {
      co_return Outcome::err(invalid(failure.what()));
    }
  }
  std::optional<bool> truncated;
  if (const auto found = root.find("truncated"); found != root.end()) {
    try {
      truncated = lazycode::schema::decodeValue<bool>(*found);
    } catch (const lazycode::schema::DecodeFailure &failure) {
      co_return Outcome::err(invalid(failure.what()));
    }
  }

  embedding::Response result;
  result.embeddings.push_back(std::move(embeddingDecoded.values));
  result.usage = gem::usage(metadata);

  Json inner = Json::object();
  if (metadata) inner["usageMetadata"] = lazycode::schema::encodeValue(*metadata);
  if (truncated) inner["truncated"] = *truncated;
  Json native = Json::object();
  native[route::media::metadataKey(context.request.model)] = std::move(inner);
  result.native = std::move(native);
  co_return Outcome::ok(std::move(result));
}

}  // namespace

route::media::EmbeddingProtocol protocol() {
  const auto identity = route::media_protocol::identity(ID, NAME, "google-vertex");
  route::media::EmbeddingProtocol out;
  out.id = ID;
  out.name = NAME;
  out.provider = "google-vertex";
  out.from = fromRequest;
  out.decode = [identity](route::executor::HttpResponse &response,
                          const route::media::DecodeContext<embedding::Request> &context) {
    return decode(response, context, identity);
  };
  return out;
}

api::EmbeddingApi api() {
  auto wire = std::make_shared<api::EmbeddingWire>();
  wire->protocol = protocol();
  wire->path = route::endpoint::EndpointPart<route::media::Body, embedding::Request>(
      [](const route::endpoint::EndpointInput<route::media::Body, embedding::Request> &input) {
        return "/models/" + input.request.model.id + ":embedContent";
      });
  api::EmbeddingApi out;
  out.name = ID;
  out.kind = api::Kind::embedding;
  out.maxValues = api::ByModel<std::size_t>(1);
  out.wire = std::move(wire);
  return out;
}

}  // namespace lazycode::ai::protocols::google_vertex_embed_content
