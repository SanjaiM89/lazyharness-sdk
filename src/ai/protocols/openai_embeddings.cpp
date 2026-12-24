#include "ai/protocols/openai_embeddings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/embedding.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/media.hpp"
#include "ai/route/media_protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/utils/json.hpp"
#include "util/base64.hpp"
#include "util/result.hpp"

namespace lazycode::ai::protocols::openai_embeddings {

namespace {

using Json = lazycode::schema::Json;

constexpr const char *ID = "openai-embeddings";
constexpr const char *NAME = "OpenAI Embeddings";

schema::Defect defect(const std::string &message) { return schema::Defect{"Error", message, std::nullopt}; }

asio::awaitable<lazycode::Result<route::media::Body, schema::AIError>> fromRequest(
    const embedding::Request &request) {
  using Outcome = lazycode::Result<route::media::Body, schema::AIError>;
  std::vector<std::string> input;
  input.reserve(request.values.size());
  for (const auto &value : request.values) {
    const auto *text = std::get_if<std::string>(&value);
    if (text == nullptr) {
      schema::Unsupported reason;
      reason.operation = "embedding.media";
      reason.provider = request.model.provider;
      reason.route = route::media::apiName(request.model);
      reason.message = std::string(NAME) +
                       " embeds text only; pass media values to a host with a multimodal embedding API";
      co_return Outcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
    input.push_back(*text);
  }

  Json body = Json::object();
  body["encoding_format"] = "float";
  if (request.native && request.native->is_object()) {
    for (const auto &[key, value] : request.native->items()) body[key] = value;
  }
  if (request.http && request.http->body && request.http->body->is_object()) {
    body = schema::mergeJsonRecords({std::optional<Json>(body), request.http->body}).value_or(Json::object());
  }
  body["model"] = request.model.id;
  Json values = Json::array();
  for (const auto &text : input) values.push_back(text);
  body["input"] = std::move(values);
  if (request.dimensions) {
    const double dimensions = *request.dimensions;
    if (std::isfinite(dimensions) && dimensions == std::floor(dimensions) &&
        dimensions >= static_cast<double>(INT64_MIN) && dimensions <= static_cast<double>(INT64_MAX)) {
      body["dimensions"] = static_cast<int64_t>(dimensions);
    } else {
      body["dimensions"] = dimensions;
    }
  }

  route::media::Body out;
  out.value = std::move(body);
  co_return Outcome::ok(std::move(out));
}

struct Item {
  int64_t index = 0;
  std::size_t position = 0;
  // Either a numeric vector or the raw base64 string.
  std::variant<std::vector<double>, std::string> embedding;
};

struct Document {
  std::vector<Item> data;
  std::optional<std::string> model;
  bool hasUsage = false;
  Json usage = Json::object();
  bool hasPromptTokens = false;
  double promptTokens = 0;
  std::optional<double> totalTokens;
};

// Schema.decodeUnknownEffect(Response) for the document this protocol reads.
std::optional<std::string> parseDocument(const Json &root, Document &out) {
  if (!root.is_object()) return "Expected an object";
  const auto data = root.find("data");
  if (data == root.end()) return "Missing key \"data\"";
  if (!data->is_array()) return "Expected \"data\" to be an array";
  for (const auto &entry : *data) {
    if (!entry.is_object()) return "Expected each embedding entry to be an object";
    Item item;
    item.position = out.data.size();
    if (const auto index = entry.find("index"); index != entry.end()) {
      if (!index->is_number()) return "Expected \"index\" to be an integer";
      const double value = index->get<double>();
      if (!std::isfinite(value) || value != std::floor(value)) return "Expected \"index\" to be an integer";
      if (value < static_cast<double>(INT64_MIN) || value > static_cast<double>(INT64_MAX))
        return "Expected \"index\" to be a safe integer";
      item.index = static_cast<int64_t>(value);
    } else {
      item.index = static_cast<int64_t>(item.position);
    }
    const auto embedding = entry.find("embedding");
    if (embedding == entry.end()) return "Missing key \"embedding\"";
    if (embedding->is_string()) {
      item.embedding = embedding->get<std::string>();
    } else if (embedding->is_array()) {
      std::vector<double> vector;
      vector.reserve(embedding->size());
      for (const auto &value : *embedding) {
        if (!value.is_number()) return "Expected each embedding component to be a number";
        vector.push_back(value.get<double>());
      }
      item.embedding = std::move(vector);
    } else {
      return "Expected \"embedding\" to be a string or an array of numbers";
    }
    out.data.push_back(std::move(item));
  }
  if (const auto model = root.find("model"); model != root.end()) {
    if (!model->is_string()) return "Expected \"model\" to be a string";
    out.model = model->get<std::string>();
  }
  if (const auto usage = root.find("usage"); usage != root.end()) {
    if (!usage->is_object()) return "Expected \"usage\" to be an object";
    out.hasUsage = true;
    out.usage = *usage;
    if (const auto prompt = usage->find("prompt_tokens"); prompt != usage->end()) {
      if (!prompt->is_number()) return "Expected \"usage.prompt_tokens\" to be a number";
      out.hasPromptTokens = true;
      out.promptTokens = prompt->get<double>();
    }
    if (const auto total = usage->find("total_tokens"); total != usage->end()) {
      if (!total->is_number()) return "Expected \"usage.total_tokens\" to be a number";
      out.totalTokens = total->get<double>();
    }
  }
  return std::nullopt;
}

std::vector<double> decodeFloats(const std::vector<uint8_t> &bytes) {
  std::vector<double> out;
  out.reserve(bytes.size() / 4);
  for (std::size_t offset = 0; offset + 4 <= bytes.size(); offset += 4) {
    const uint32_t bits = static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
                          (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
                          (static_cast<uint32_t>(bytes[offset + 3]) << 24);
    float value = 0.0f;
    static_assert(sizeof(value) == sizeof(bits));
    std::memcpy(&value, &bits, sizeof(value));
    out.push_back(static_cast<double>(value));
  }
  return out;
}

asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> decode(
    route::executor::HttpResponse &response, const route::media::DecodeContext<embedding::Request> &context,
    const route::media_protocol::Identity &identity) {
  using Outcome = lazycode::Result<embedding::Response, schema::AIError>;
  auto textResult = co_await route::media_protocol::text(identity, response);
  if (!textResult) co_return Outcome::err(std::move(textResult).error());
  auto output = std::move(textResult).value();

  Json root;
  try {
    root = utils::json::decodeJson(output.body);
  } catch (const std::exception &error) {
    co_return Outcome::err(output.invalid(std::string(NAME) + " returned an invalid response", defect(error.what())));
  }
  Document document;
  if (const auto problem = parseDocument(root, document)) {
    co_return Outcome::err(
        output.invalid(std::string(NAME) + " returned an invalid response", defect(*problem)));
  }

  std::vector<Item> items = std::move(document.data);
  std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.index < b.index; });

  std::vector<std::vector<double>> embeddings;
  embeddings.reserve(items.size());
  for (const auto &item : items) {
    if (const auto *numbers = std::get_if<std::vector<double>>(&item.embedding)) {
      embeddings.push_back(*numbers);
      continue;
    }
    const std::string &encoded = std::get<std::string>(item.embedding);
    std::vector<uint8_t> bytes;
    try {
      bytes = lazycode::util::base64ToBytes(encoded);
    } catch (const std::exception &error) {
      co_return Outcome::err(
          output.invalid(std::string(NAME) + " returned an invalid base64 embedding", defect(error.what())));
    }
    if (bytes.size() % 4 != 0) {
      co_return Outcome::err(output.invalid(
          std::string(NAME) + " returned an invalid base64 embedding: byte length " +
              std::to_string(bytes.size()) + " is not a multiple of 4",
          std::nullopt));
    }
    embeddings.push_back(decodeFloats(bytes));
  }

  embedding::Response result;
  result.embeddings = std::move(embeddings);
  if (document.hasUsage && document.hasPromptTokens) {
    schema::Usage usage;
    usage.inputTokens = document.promptTokens;
    if (document.totalTokens) usage.totalTokens = *document.totalTokens;
    result.usage = std::move(usage);
  }
  Json inner = Json::object();
  if (document.model) inner["model"] = *document.model;
  if (document.hasUsage) inner["usage"] = document.usage;
  Json native = Json::object();
  native[route::media::metadataKey(context.request.model)] = std::move(inner);
  result.native = std::move(native);
  co_return Outcome::ok(std::move(result));
}

}  // namespace

route::media::EmbeddingProtocol protocol() {
  const auto identity = route::media_protocol::identity(ID, NAME, "openai");
  route::media::EmbeddingProtocol out;
  out.id = ID;
  out.name = NAME;
  out.provider = "openai";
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
  wire->path = route::endpoint::EndpointPart<route::media::Body, embedding::Request>(std::string(PATH));
  api::EmbeddingApi out;
  out.name = ID;
  out.kind = api::Kind::embedding;
  out.wire = std::move(wire);
  return out;
}

}  // namespace lazycode::ai::protocols::openai_embeddings
