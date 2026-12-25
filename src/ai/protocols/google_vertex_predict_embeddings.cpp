#include "ai/protocols/google_vertex_predict_embeddings.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/embedding.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/media.hpp"
#include "ai/route/media_protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/utils/json.hpp"
#include "util/result.hpp"

namespace lazycode::ai::protocols::google_vertex_predict_embeddings {

namespace {

using Json = lazycode::schema::Json;

constexpr const char *ID = "google-vertex-predict-embeddings";
constexpr const char *NAME = "Google Vertex text embeddings";

schema::Defect defect(const std::string &message) { return schema::Defect{"Error", message, std::nullopt}; }

Json dimensionsJson(double dimensions) {
  if (std::isfinite(dimensions) && dimensions == std::floor(dimensions) &&
      dimensions >= static_cast<double>(INT64_MIN) && dimensions <= static_cast<double>(INT64_MAX)) {
    return Json(static_cast<int64_t>(dimensions));
  }
  return Json(dimensions);
}

asio::awaitable<lazycode::Result<route::media::Body, schema::AIError>> fromRequest(
    const embedding::Request &request) {
  using Outcome = lazycode::Result<route::media::Body, schema::AIError>;

  std::vector<std::string> contents;
  contents.reserve(request.values.size());
  for (const auto &value : request.values) {
    const auto *text = std::get_if<std::string>(&value);
    if (text == nullptr) {
      schema::Unsupported reason;
      reason.operation = "embedding.media";
      reason.provider = request.model.provider;
      reason.route = route::media::apiName(request.model);
      reason.message = request.model.id +
                       " on Vertex :predict embeds text only; use gemini-embedding-2 for media values";
      co_return Outcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
    contents.push_back(*text);
  }

  std::optional<Json> taskType;
  std::optional<Json> title;
  Json parameters = Json::object();
  if (request.native && request.native->is_object()) {
    for (const auto &[key, value] : request.native->items()) {
      if (key == "taskType") {
        taskType = value;
      } else if (key == "title") {
        title = value;
      } else {
        parameters[key] = value;
      }
    }
  }

  Json instance = Json::object();
  if (taskType) {
    instance["task_type"] = *taskType;
  } else if (request.inputType) {
    if (*request.inputType == "query") instance["task_type"] = "RETRIEVAL_QUERY";
    else if (*request.inputType == "document") instance["task_type"] = "RETRIEVAL_DOCUMENT";
  }
  if (title) instance["title"] = *title;

  Json merged = Json::object();
  if (request.dimensions) merged["outputDimensionality"] = dimensionsJson(*request.dimensions);
  for (const auto &[key, value] : parameters.items()) merged[key] = value;

  Json base = Json::object();
  Json instances = Json::array();
  for (const auto &content : contents) {
    Json entry = Json::object();
    entry["content"] = content;
    for (const auto &[key, value] : instance.items()) entry[key] = value;
    instances.push_back(std::move(entry));
  }
  base["instances"] = std::move(instances);
  if (!merged.empty()) base["parameters"] = std::move(merged);

  const std::vector<std::optional<Json>> layers{
      std::optional<Json>(std::move(base)),
      request.http && request.http->body ? std::optional<Json>(*request.http->body) : std::nullopt,
  };
  route::media::Body out;
  out.value = schema::mergeJsonRecords(layers).value_or(Json::object());
  co_return Outcome::ok(std::move(out));
}

struct Prediction {
  std::vector<double> values;
  Json statistics = Json::object();
  std::optional<double> tokenCount;
};

std::optional<std::string> parseStatistics(const Json &value, Json &encoded, std::optional<double> &tokenCount) {
  if (!value.is_object()) return "Expected \"statistics\" to be an object";
  for (const auto &[key, field] : value.items()) {
    if (key == "token_count") {
      if (!field.is_number()) return "Expected \"statistics.token_count\" to be a number";
      tokenCount = field.get<double>();
    } else if (key == "truncated") {
      if (!field.is_boolean()) return "Expected \"statistics.truncated\" to be a boolean";
    }
    encoded[key] = field;
  }
  return std::nullopt;
}

std::optional<std::string> parseDocument(const Json &root, std::vector<Prediction> &predictions,
                                         std::optional<Json> &metadata) {
  if (!root.is_object()) return "Expected an object";
  const auto foundPredictions = root.find("predictions");
  if (foundPredictions == root.end()) return "Missing key \"predictions\"";
  if (!foundPredictions->is_array()) return "Expected \"predictions\" to be an array";

  for (const auto &entry : *foundPredictions) {
    if (!entry.is_object()) return "Expected each prediction to be an object";
    const auto embeddings = entry.find("embeddings");
    if (embeddings == entry.end()) return "Missing key \"embeddings\"";
    if (!embeddings->is_object()) return "Expected \"embeddings\" to be an object";
    const auto values = embeddings->find("values");
    if (values == embeddings->end()) return "Missing key \"values\"";
    if (!values->is_array()) return "Expected \"values\" to be an array";

    Prediction prediction;
    prediction.values.reserve(values->size());
    for (const auto &item : *values) {
      if (!item.is_number()) return "Expected each value to be a number";
      prediction.values.push_back(item.get<double>());
    }
    if (const auto statistics = embeddings->find("statistics"); statistics != embeddings->end()) {
      if (const auto problem = parseStatistics(*statistics, prediction.statistics, prediction.tokenCount)) {
        return problem;
      }
    }
    predictions.push_back(std::move(prediction));
  }

  if (const auto foundMetadata = root.find("metadata"); foundMetadata != root.end()) {
    if (!foundMetadata->is_object()) return "Expected \"metadata\" to be an object";
    metadata = *foundMetadata;
  }
  return std::nullopt;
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

  std::vector<Prediction> predictions;
  std::optional<Json> metadata;
  if (const auto problem = parseDocument(root, predictions, metadata)) {
    co_return Outcome::err(invalid(*problem));
  }

  embedding::Response result;
  Json statistics = Json::array();
  bool everyTokenCount = true;
  double inputTokens = 0;
  for (auto &prediction : predictions) {
    result.embeddings.push_back(std::move(prediction.values));
    statistics.push_back(prediction.statistics);
    if (prediction.tokenCount) {
      inputTokens += *prediction.tokenCount;
    } else {
      everyTokenCount = false;
    }
  }
  if (everyTokenCount) {
    schema::Usage usage;
    usage.inputTokens = inputTokens;
    result.usage = std::move(usage);
  }

  Json inner = Json::object();
  inner["statistics"] = std::move(statistics);
  if (metadata) inner["metadata"] = std::move(*metadata);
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
        const std::string &id = input.request.model.id;
        const bool endpoint = id.rfind("endpoints/", 0) == 0;
        return "/" + (endpoint ? id : "models/" + id) + ":predict";
      });
  api::EmbeddingApi out;
  out.name = ID;
  out.kind = api::Kind::embedding;
  out.maxValues = api::ByModel<std::size_t>(MAX_INSTANCES);
  out.wire = std::move(wire);
  return out;
}

}  // namespace lazycode::ai::protocols::google_vertex_predict_embeddings
