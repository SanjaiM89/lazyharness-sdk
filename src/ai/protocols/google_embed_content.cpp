#include "ai/protocols/google_embed_content.hpp"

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

namespace lazycode::ai::protocols::google_embed_content {

namespace {

using Json = lazycode::schema::Json;
namespace gem = protocols::utils::gemini_embed_content;

constexpr const char *ID = "google-embed-content";
constexpr const char *NAME = "Google embedContent";

schema::Defect defect(const std::string &message) { return schema::Defect{"Error", message, std::nullopt}; }

asio::awaitable<lazycode::Result<route::media::Body, schema::AIError>> fromRequest(
    const embedding::Request &request) {
  using Outcome = lazycode::Result<route::media::Body, schema::AIError>;
  const Json fields = gem::config(request);
  Json requests = Json::array();
  for (const auto &value : request.values) {
    auto content = gem::content(NAME, value);
    if (!content) co_return Outcome::err(content.error());
    Json entry = Json::object();
    entry["model"] = "models/" + request.model.id;
    entry["content"] = Json{{"parts", content.value().parts}};
    if (fields.is_object()) {
      for (const auto &[key, field] : fields.items()) entry[key] = field;
    }
    requests.push_back(std::move(entry));
  }
  const std::vector<std::optional<Json>> layers{
      std::optional<Json>(Json{{"requests", std::move(requests)}}),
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

  const auto embeddings = root.find("embeddings");
  if (embeddings == root.end() || !embeddings->is_array())
    co_return Outcome::err(invalid("expected \"embeddings\" to be an array"));

  embedding::Response result;
  try {
    for (const auto &entry : *embeddings) {
      result.embeddings.push_back(lazycode::schema::decodeValue<gem::Values>(entry).values);
    }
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
  result.usage = gem::usage(metadata);

  Json inner = Json::object();
  if (metadata) {
    inner["usageMetadata"] = lazycode::schema::encodeValue(*metadata);
  }
  Json native = Json::object();
  native[route::media::metadataKey(context.request.model)] = std::move(inner);
  result.native = std::move(native);
  co_return Outcome::ok(std::move(result));
}

}  // namespace

route::media::EmbeddingProtocol protocol() {
  const auto identity = route::media_protocol::identity(ID, NAME, "google");
  route::media::EmbeddingProtocol out;
  out.id = ID;
  out.name = NAME;
  out.provider = "google";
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
        return "/models/" + input.request.model.id + ":batchEmbedContents";
      });
  api::EmbeddingApi out;
  out.name = ID;
  out.kind = api::Kind::embedding;
  out.maxValues = api::ByModel<std::size_t>(MAX_BATCH);
  out.wire = std::move(wire);
  return out;
}

}  // namespace lazycode::ai::protocols::google_embed_content
