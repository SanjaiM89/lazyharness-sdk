#include "ai/protocols/utils/gemini_embed_content.hpp"

#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "ai/protocols/utils/media_input.hpp"

namespace lazycode::ai::protocols::utils::gemini_embed_content {

namespace {

Json mediaPartJson(const gemini_generate_content::MediaPart &part) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, gemini_generate_content::FileData>) {
          return Json{{"fileData", {{"mimeType", item.mimeType}, {"fileUri", item.fileUri}}}};
        } else {
          return Json{{"inlineData", {{"mimeType", item.mimeType}, {"data", item.data}}}};
        }
      },
      part);
}

}  // namespace

lazycode::Result<Content, schema::AIError> content(const std::string &name, const embedding::Value &value) {
  using Outcome = lazycode::Result<Content, schema::AIError>;
  if (const auto *text = std::get_if<std::string>(&value)) {
    return Outcome::ok(Content{std::vector<Json>{Json{{"text", *text}}}});
  }
  auto part = gemini_generate_content::mediaPart(name, std::get<media::Asset>(value));
  if (!part) return Outcome::err(part.error());
  return Outcome::ok(Content{std::vector<Json>{mediaPartJson(part.value())}});
}

Json config(const embedding::Request &request) {
  Json out = Json::object();
  if (request.inputType) {
    if (*request.inputType == "query") out["taskType"] = "RETRIEVAL_QUERY";
    else if (*request.inputType == "document") out["taskType"] = "RETRIEVAL_DOCUMENT";
  }
  if (request.dimensions) out["outputDimensionality"] = *request.dimensions;
  if (request.native && request.native->is_object()) {
    for (const auto &[key, value] : request.native->items()) out[key] = value;
  }
  return out;
}

std::optional<schema::Usage> usage(const std::optional<UsageMetadata> &metadata) {
  if (!metadata || !metadata->promptTokenCount) return std::nullopt;
  schema::Usage out;
  out.inputTokens = metadata->promptTokenCount;
  gemini_generate_content::applyModalityUsage(
      out, gemini_generate_content::modalityUsage(metadata->promptTokenDetails, std::nullopt));
  return out;
}

}  // namespace lazycode::ai::protocols::utils::gemini_embed_content

namespace lazycode::schema {

using namespace lazycode::ai::protocols::utils::gemini_embed_content;

Values Codec<Values>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return Values{fields.required<std::vector<double>>("values")};
}

Json Codec<Values>::encode(const Values &value) {
  return Json{{"values", value.values}};
}

UsageMetadata Codec<UsageMetadata>::decode(const Json &value) {
  if (!value.is_object()) detail::mismatch("object", value);
  ObjectDecoder fields(value);
  UsageMetadata out;
  if (value.contains("promptTokenCount")) out.promptTokenCount = fields.optional<double>("promptTokenCount");
  if (value.contains("promptTokenDetails")) {
    out.promptTokenDetails =
        lazycode::ai::protocols::utils::gemini_generate_content::decodeModalityTokenCounts(value["promptTokenDetails"]);
  }
  for (const auto &[key, field] : value.items()) {
    if (key != "promptTokenCount" && key != "promptTokenDetails") out.rest[key] = field;
  }
  return out;
}

Json Codec<UsageMetadata>::encode(const UsageMetadata &value) {
  Json out = value.rest.is_object() ? value.rest : Json::object();
  if (value.promptTokenCount) out["promptTokenCount"] = *value.promptTokenCount;
  if (value.promptTokenDetails) {
    Json details = Json::array();
    for (const auto &item : *value.promptTokenDetails) {
      Json entry = Json::object();
      entry["modality"] = item.modality;
      if (item.tokenCount) entry["tokenCount"] = *item.tokenCount;
      details.push_back(std::move(entry));
    }
    out["promptTokenDetails"] = std::move(details);
  }
  return out;
}

}  // namespace lazycode::schema
