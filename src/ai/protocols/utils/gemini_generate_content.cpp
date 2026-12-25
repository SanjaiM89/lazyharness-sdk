#include "ai/protocols/utils/gemini_generate_content.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "ai/protocols/utils/media_input.hpp"
#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::protocols::utils::gemini_generate_content {

namespace {

const std::string PROVIDER = "google";

const std::set<std::string> &contentFilterReasons() {
  static const std::set<std::string> reasons = {
      "IMAGE_SAFETY",          "RECITATION",       "SAFETY",          "BLOCKLIST",
      "PROHIBITED_CONTENT",    "SPII",             "MODEL_ARMOR",     "IMAGE_PROHIBITED_CONTENT",
      "IMAGE_RECITATION",      "LANGUAGE",
  };
  return reasons;
}

bool startsWithHttp(const std::string &value) {
  std::string prefix = value.substr(0, std::min<size_t>(value.size(), 8));
  std::transform(prefix.begin(), prefix.end(), prefix.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return prefix.starts_with("http://") || prefix.starts_with("https://");
}

Json modalityCountsToJson(const ModalityTokenCounts &counts) {
  Json out = Json::array();
  for (const auto &item : counts) {
    Json entry = Json::object();
    entry["modality"] = item.modality;
    if (item.tokenCount) entry["tokenCount"] = *item.tokenCount;
    out.push_back(std::move(entry));
  }
  return out;
}

}  // namespace

std::optional<ModalityTokenCounts> decodeModalityTokenCounts(const Json &value) {
  try {
    return lazycode::schema::decodeValue<ModalityTokenCounts>(value);
  } catch (const lazycode::schema::DecodeFailure &) {
    return std::nullopt;
  }
}

schema::AIError detail::blockedError(const std::string &name, const std::string &blockReason,
                                     const std::optional<std::string> &blockReasonMessage, const std::string &frame) {
  schema::ContentFilter reason;
  reason.message = name + " blocked the request (" + blockReason + ")" +
                   (blockReasonMessage ? ": " + *blockReasonMessage : "");
  reason.body = frame;
  reason.code = lazycode::ai::utils::provider_codes::reportedCode(frame, std::nullopt);
  return schema::AIError{reason, std::nullopt};
}

std::optional<schema::AIError> detail::stoppedError(const std::string &name,
                                                    const std::optional<std::string> &finishReason,
                                                    const std::string &frame, const std::string &partial) {
  if (contentFiltered(finishReason)) {
    schema::ContentFilter reason;
    reason.message = name + " withheld its output (" + *finishReason + ")";
    reason.body = frame;
    reason.code = lazycode::ai::utils::provider_codes::reportedCode(frame, std::nullopt);
    return schema::AIError{reason, std::nullopt};
  }
  if (finishReason && *finishReason == "MAX_TOKENS") {
    schema::Incomplete reason;
    reason.message = name + " stopped at its output token limit (" + *finishReason + ")";
    reason.body = frame;
    reason.finish = schema::FinishDetails{schema::FinishReason::length, std::nullopt, *finishReason};
    schema::AIError error{reason, std::nullopt};
    return schema::withPartial(std::move(error), schema::PartialResponse{partial});
  }
  return std::nullopt;
}

bool contentFiltered(const std::optional<std::string> &finishReason) {
  return finishReason && contentFilterReasons().contains(*finishReason);
}

std::optional<schema::Usage> usage(const std::optional<UsageMetadata> &metadata) {
  if (!metadata) return std::nullopt;
  const UsageMetadata &value = *metadata;
  const auto promptTokens = shared::sumTokens({value.promptTokenCount, value.toolUsePromptTokenCount});
  const auto cached = value.cachedContentTokenCount;
  const auto thoughts = value.thoughtsTokenCount;
  const auto visible = value.candidatesTokenCount;
  const auto nonCached = shared::subtractTokens(promptTokens, cached);
  std::optional<double> outputTokens;
  if (visible) outputTokens = *visible + thoughts.value_or(0);
  schema::Usage out;
  out.inputTokens = promptTokens;
  out.outputTokens = outputTokens;
  out.nonCachedInputTokens = nonCached;
  out.cacheReadInputTokens = cached;
  out.reasoningTokens = thoughts;
  out.totalTokens = shared::totalTokens(promptTokens, outputTokens, value.totalTokenCount);
  if (value.cost) out.cost = shared::charged(*value.cost);
  applyModalityUsage(out, modalityUsage(value.promptTokensDetails, value.candidatesTokensDetails));
  out.native = Json{{"google", lazycode::schema::encodeValue(value)}};
  return out;
}

namespace {

template <class Use, class Meter>
std::optional<Use> convertFlow(const std::optional<shared::TokenFlow> &flow) {
  if (!flow) return std::nullopt;
  Use out;
  if (flow->input) {
    Meter meter;
    meter.tokens = flow->input->tokens;
    out.input = meter;
  }
  if (flow->output) {
    Meter meter;
    meter.tokens = flow->output->tokens;
    out.output = meter;
  }
  if (!out.input && !out.output) return std::nullopt;
  return out;
}

}  // namespace

void applyModalityUsage(schema::Usage &out, const shared::ModalityUsage &modality) {
  out.image = convertFlow<schema::Usage::ImageUse, schema::ImageMeter>(modality.image);
  out.audio = convertFlow<schema::Usage::AudioUse, schema::AudioMeter>(modality.audio);
  out.video = convertFlow<schema::Usage::VideoUse, schema::VideoMeter>(modality.video);
}

shared::ModalityUsage modalityUsage(const std::optional<ModalityTokenCounts> &prompt,
                                    const std::optional<ModalityTokenCounts> &candidates) {
  const auto convert = [](const std::optional<ModalityTokenCounts> &counts) {
    std::vector<shared::ModalityTokens> out;
    if (!counts) return out;
    out.reserve(counts->size());
    for (const auto &item : *counts) out.push_back(shared::ModalityTokens{item.modality, item.tokenCount});
    return out;
  };
  return shared::modalityUsage(convert(prompt), convert(candidates));
}

schema::NativeMetadata nativeMetadata(const Metadata &state) {
  Json google = Json::object();
  if (state.finishReason) google["finishReason"] = *state.finishReason;
  if (state.modelVersion) google["modelVersion"] = *state.modelVersion;
  if (state.responseId) google["responseId"] = *state.responseId;
  return Json{{"google", std::move(google)}};
}

std::string path(const std::string &model, route::media_protocol::Mode mode) {
  return mode == route::media_protocol::Mode::stream ? "/models/" + model + ":streamGenerateContent?alt=sse"
                                                     : "/models/" + model + ":generateContent";
}

route::framing::ByteStream frames(route::framing::ByteStream bytes, route::media_protocol::Mode mode) {
  if (mode == route::media_protocol::Mode::stream) return route::framing::sse.frame(std::move(bytes));
  return route::framing::document.frame(std::move(bytes));
}

media::Asset toolMedia(const lazycode::schema::tool::FileContent &item) {
  if (item.mime.starts_with("video/") && item.uri.starts_with("gs://")) {
    return media::ref(PROVIDER, item.uri, item.mime);
  }
  return shared::toolFileMedia(item).media;
}

lazycode::Result<MediaPart, schema::AIError> mediaPart(const std::string &route, const media::Asset &asset) {
  using Outcome = lazycode::Result<MediaPart, schema::AIError>;
  std::optional<std::string> fileUri;
  if (asset.kind() == media::Kind::video) {
    if (const auto *url = std::get_if<media::UrlSource>(&asset.source); url && startsWithHttp(url->url)) {
      fileUri = url->url;
    }
  }
  if (!fileUri) fileUri = media_input::refID(asset, PROVIDER);
  if (fileUri) return Outcome::ok(MediaPart{FileData{asset.mediaType, *fileUri}});
  auto inlineMedia = shared::requireInlineMedia(route, asset);
  if (!inlineMedia) return Outcome::err(inlineMedia.error());
  return Outcome::ok(MediaPart{InlineData{inlineMedia->mediaType, inlineMedia->base64}});
}

}  // namespace lazycode::ai::protocols::utils::gemini_generate_content

namespace lazycode::schema {

using namespace lazycode::ai::protocols::utils::gemini_generate_content;

SafetySetting Codec<SafetySetting>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return SafetySetting{fields.required<std::string>("category"), fields.required<std::string>("threshold")};
}

Json Codec<SafetySetting>::encode(const SafetySetting &value) {
  return Json{{"category", value.category}, {"threshold", value.threshold}};
}

ModalityTokenCount Codec<ModalityTokenCount>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return ModalityTokenCount{fields.required<std::string>("modality"), fields.optional<double>("tokenCount")};
}

Json Codec<ModalityTokenCount>::encode(const ModalityTokenCount &value) {
  Json out = Json::object();
  out["modality"] = value.modality;
  if (value.tokenCount) out["tokenCount"] = *value.tokenCount;
  return out;
}

UsageMetadata Codec<UsageMetadata>::decode(const Json &value) {
  if (!value.is_object()) detail::mismatch("object", value);
  ObjectDecoder fields(value);
  UsageMetadata out;
  if (value.contains("promptTokenCount")) out.promptTokenCount = fields.nullable<double>("promptTokenCount");
  if (value.contains("cachedContentTokenCount"))
    out.cachedContentTokenCount = fields.nullable<double>("cachedContentTokenCount");
  if (value.contains("toolUsePromptTokenCount"))
    out.toolUsePromptTokenCount = fields.nullable<double>("toolUsePromptTokenCount");
  if (value.contains("candidatesTokenCount"))
    out.candidatesTokenCount = fields.nullable<double>("candidatesTokenCount");
  if (value.contains("thoughtsTokenCount")) out.thoughtsTokenCount = fields.nullable<double>("thoughtsTokenCount");
  if (value.contains("totalTokenCount")) out.totalTokenCount = fields.nullable<double>("totalTokenCount");
  if (value.contains("cost")) {
    const Json &cost = value["cost"];
    if (cost.is_number()) {
      const double number = cost.get<double>();
      if (std::isfinite(number) && number >= 0) out.cost = number;
    }
  }
  if (value.contains("promptTokensDetails")) {
    out.promptTokensDetails = decodeModalityTokenCounts(value["promptTokensDetails"]);
  }
  if (value.contains("candidatesTokensDetails")) {
    out.candidatesTokensDetails = decodeModalityTokenCounts(value["candidatesTokensDetails"]);
  }
  static const std::set<std::string> known = {
      "promptTokenCount",       "cachedContentTokenCount",   "toolUsePromptTokenCount", "candidatesTokenCount",
      "thoughtsTokenCount",     "totalTokenCount",           "cost",
      "promptTokensDetails",    "candidatesTokensDetails",
  };
  for (const auto &[key, field] : value.items()) {
    if (!known.contains(key)) out.rest[key] = field;
  }
  return out;
}

Json Codec<UsageMetadata>::encode(const UsageMetadata &value) {
  Json out = value.rest.is_object() ? value.rest : Json::object();
  if (value.promptTokenCount) out["promptTokenCount"] = *value.promptTokenCount;
  if (value.cachedContentTokenCount) out["cachedContentTokenCount"] = *value.cachedContentTokenCount;
  if (value.toolUsePromptTokenCount) out["toolUsePromptTokenCount"] = *value.toolUsePromptTokenCount;
  if (value.candidatesTokenCount) out["candidatesTokenCount"] = *value.candidatesTokenCount;
  if (value.thoughtsTokenCount) out["thoughtsTokenCount"] = *value.thoughtsTokenCount;
  if (value.totalTokenCount) out["totalTokenCount"] = *value.totalTokenCount;
  if (value.cost) out["cost"] = *value.cost;
  if (value.promptTokensDetails) out["promptTokensDetails"] = modalityCountsToJson(*value.promptTokensDetails);
  if (value.candidatesTokensDetails) {
    out["candidatesTokensDetails"] = modalityCountsToJson(*value.candidatesTokensDetails);
  }
  return out;
}

}  // namespace lazycode::schema
