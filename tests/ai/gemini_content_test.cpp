#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/embedding.hpp"
#include "ai/media.hpp"
#include "ai/protocols/utils/gemini_embed_content.hpp"
#include "ai/protocols/utils/gemini_generate_content.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/media_protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/base64.hpp"
#include "util/stream.hpp"

namespace {

namespace emb = lazycode::ai::protocols::utils::gemini_embed_content;
namespace embedding = lazycode::ai::embedding;
namespace gen = lazycode::ai::protocols::utils::gemini_generate_content;
namespace media = lazycode::ai::media;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;

using Json = lazycode::schema::Json;
using Candidate = gen::Chunk<Json>::Candidate;

}  // namespace

TEST_CASE("Gemini SafetySetting codec accepts known and provider-defined strings", "[gemini-content]") {
  const Json input = {{"category", "HARM_CATEGORY_HATE_SPEECH"}, {"threshold", "BLOCK_NONE"}};
  const auto setting = lazycode::schema::decodeValue<gen::SafetySetting>(input);
  REQUIRE(setting == gen::SafetySetting{"HARM_CATEGORY_HATE_SPEECH", "BLOCK_NONE"});
  REQUIRE(lazycode::schema::encodeValue(setting) == input);

  const Json custom = {{"category", "HARM_CATEGORY_CUSTOM"}, {"threshold", "OFF"}};
  REQUIRE(lazycode::schema::decodeValue<gen::SafetySetting>(custom) ==
          gen::SafetySetting{"HARM_CATEGORY_CUSTOM", "OFF"});

  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<gen::SafetySetting>(Json{{"category", "X"}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<gen::SafetySetting>(
                        Json{{"category", "X"}, {"threshold", 1}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<gen::SafetySetting>(Json("not an object")),
                    lazycode::schema::DecodeFailure);
}

TEST_CASE("Gemini modality token counts decode leniently", "[gemini-content]") {
  const auto counts = gen::decodeModalityTokenCounts(
      Json::array({{{"modality", "TEXT"}, {"tokenCount", 3}}, {{"modality", "IMAGE"}}}));
  REQUIRE(counts.has_value());
  REQUIRE(counts->size() == 2);
  REQUIRE((*counts)[0] == gen::ModalityTokenCount{"TEXT", 3});
  REQUIRE((*counts)[1] == gen::ModalityTokenCount{"IMAGE", std::nullopt});

  const auto empty = gen::decodeModalityTokenCounts(Json::array());
  REQUIRE(empty.has_value());
  REQUIRE(empty->empty());

  REQUIRE(!gen::decodeModalityTokenCounts(Json("bad")).has_value());
  REQUIRE(!gen::decodeModalityTokenCounts(Json(nullptr)).has_value());
  REQUIRE(!gen::decodeModalityTokenCounts(Json::array({Json{{"tokenCount", 1}}})).has_value());
  REQUIRE(!gen::decodeModalityTokenCounts(Json::array({Json{{"modality", "TEXT"}, {"tokenCount", "1"}}})).has_value());

  const auto decoded = lazycode::schema::decodeValue<gen::ModalityTokenCount>(Json{{"modality", "AUDIO"}});
  REQUIRE(decoded == gen::ModalityTokenCount{"AUDIO", std::nullopt});
  REQUIRE(lazycode::schema::encodeValue(decoded) == Json{{"modality", "AUDIO"}});
  REQUIRE(lazycode::schema::encodeValue(gen::ModalityTokenCount{"AUDIO", 4.0}) ==
          Json{{"modality", "AUDIO"}, {"tokenCount", 4.0}});
}

TEST_CASE("Gemini generate usage metadata decodes nullable fields and preserves rest", "[gemini-content]") {
  const Json input = {
      {"promptTokenCount", 10},
      {"cachedContentTokenCount", 4},
      {"toolUsePromptTokenCount", 2},
      {"candidatesTokenCount", 7},
      {"thoughtsTokenCount", 3},
      {"totalTokenCount", 25},
      {"cost", 0.5},
      {"promptTokensDetails", Json::array({{{"modality", "TEXT"}, {"tokenCount", 8}}, {{"modality", "IMAGE"}}})},
      {"candidatesTokensDetails", Json::array({{{"modality", "AUDIO"}, {"tokenCount", 7}}})},
      {"extraField", {{"nested", true}}},
  };
  const auto decoded = lazycode::schema::decodeValue<gen::UsageMetadata>(input);
  REQUIRE(decoded.promptTokenCount == 10.0);
  REQUIRE(decoded.cachedContentTokenCount == 4.0);
  REQUIRE(decoded.toolUsePromptTokenCount == 2.0);
  REQUIRE(decoded.candidatesTokenCount == 7.0);
  REQUIRE(decoded.thoughtsTokenCount == 3.0);
  REQUIRE(decoded.totalTokenCount == 25.0);
  REQUIRE(decoded.cost == 0.5);
  REQUIRE(decoded.promptTokensDetails.has_value());
  REQUIRE(decoded.promptTokensDetails->size() == 2);
  REQUIRE((*decoded.promptTokensDetails)[0] == gen::ModalityTokenCount{"TEXT", 8});
  REQUIRE((*decoded.promptTokensDetails)[1] == gen::ModalityTokenCount{"IMAGE", std::nullopt});
  REQUIRE(decoded.candidatesTokensDetails.has_value());
  REQUIRE(decoded.candidatesTokensDetails->size() == 1);
  REQUIRE(decoded.rest == Json{{"extraField", {{"nested", true}}}});
  REQUIRE(lazycode::schema::encodeValue(decoded) == input);

  const Json lenientInput = {
      {"promptTokenCount", nullptr},
      {"candidatesTokenCount", nullptr},
      {"cost", -1},
      {"promptTokensDetails", "malformed"},
      {"candidatesTokensDetails", Json::array({Json{{"tokenCount", 1}}})},
      {"kept", "yes"},
  };
  const auto lenient = lazycode::schema::decodeValue<gen::UsageMetadata>(lenientInput);
  REQUIRE(!lenient.promptTokenCount.has_value());
  REQUIRE(!lenient.candidatesTokenCount.has_value());
  REQUIRE(!lenient.cost.has_value());
  REQUIRE(!lenient.promptTokensDetails.has_value());
  REQUIRE(!lenient.candidatesTokensDetails.has_value());
  REQUIRE(lenient.rest == Json{{"kept", "yes"}});
  REQUIRE(lazycode::schema::encodeValue(lenient) == Json{{"kept", "yes"}});

  const auto nonNegativeCost = lazycode::schema::decodeValue<gen::UsageMetadata>(Json{{"cost", 0}});
  REQUIRE(nonNegativeCost.cost == 0.0);
  const auto stringCost = lazycode::schema::decodeValue<gen::UsageMetadata>(Json{{"cost", "0.5"}});
  REQUIRE(!stringCost.cost.has_value());
  const auto nullCost = lazycode::schema::decodeValue<gen::UsageMetadata>(Json{{"cost", nullptr}});
  REQUIRE(!nullCost.cost.has_value());

  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<gen::UsageMetadata>(Json{{"promptTokenCount", "10"}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<gen::UsageMetadata>(Json("not an object")),
                    lazycode::schema::DecodeFailure);
}

TEST_CASE("Gemini chunk decoding tracks candidates, feedback, usage and metadata", "[gemini-content]") {
  const Json input = {
      {"candidates",
       Json::array({Json{{"content", {{"parts", Json::array({{{"text", "hello"}}, {{"thought", true}}})}}},
                          {"finishReason", "STOP"}}})},
      {"promptFeedback", {{"blockReason", "SAFETY"}, {"blockReasonMessage", "blocked prompt"}}},
      {"usageMetadata", {{"promptTokenCount", 3}}},
      {"modelVersion", "gemini-2.5-flash"},
      {"responseId", "resp-1"},
      {"unknownKey", 42},
  };
  const auto decoded = gen::decodeChunk<Json>(input);
  REQUIRE(decoded.hasValue());
  const auto &chunk = decoded.value();
  REQUIRE(chunk.candidates.has_value());
  REQUIRE(chunk.candidates->size() == 1);
  REQUIRE((*chunk.candidates)[0].finishReason == std::optional<std::string>("STOP"));
  REQUIRE((*chunk.candidates)[0].content.has_value());
  REQUIRE((*chunk.candidates)[0].content->parts.has_value());
  REQUIRE((*chunk.candidates)[0].content->parts->size() == 2);
  REQUIRE((*(*chunk.candidates)[0].content->parts)[0] == Json{{"text", "hello"}});
  REQUIRE((*(*chunk.candidates)[0].content->parts)[1] == Json{{"thought", true}});
  REQUIRE(chunk.promptFeedback.has_value());
  REQUIRE(chunk.promptFeedback->blockReason == std::optional<std::string>("SAFETY"));
  REQUIRE(chunk.promptFeedback->blockReasonMessage == std::optional<std::string>("blocked prompt"));
  REQUIRE(chunk.usageMetadata.has_value());
  REQUIRE(chunk.usageMetadata->promptTokenCount == 3.0);
  REQUIRE(chunk.modelVersion == std::optional<std::string>("gemini-2.5-flash"));
  REQUIRE(chunk.responseId == std::optional<std::string>("resp-1"));

  const auto empty = gen::decodeChunk<Json>(Json::object());
  REQUIRE(empty.hasValue());
  REQUIRE(!empty.value().candidates.has_value());
  REQUIRE(!empty.value().promptFeedback.has_value());
  REQUIRE(!empty.value().usageMetadata.has_value());
  REQUIRE(!empty.value().modelVersion.has_value());
  REQUIRE(!empty.value().responseId.has_value());

  const auto typed = gen::decodeChunk<gen::SafetySetting>(
      Json{{"candidates", Json::array({Json{{"content",
                                             {{"parts", Json::array({Json{{"category", "C"}, {"threshold", "T"}}})}}}}})}});
  REQUIRE(typed.hasValue());
  REQUIRE((*typed.value().candidates)[0].content->parts->size() == 1);
  REQUIRE((*(*typed.value().candidates)[0].content->parts)[0] == gen::SafetySetting{"C", "T"});
  REQUIRE(!gen::decodeChunk<gen::SafetySetting>(
               Json{{"candidates", Json::array({Json{{"content", {{"parts", Json::array({Json::object()})}}}}})}})
               .hasValue());

  REQUIRE(!gen::decodeChunk<Json>(Json("not an object")).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"candidates", "bad"}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"candidates", Json(nullptr)}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"candidates", Json::array({Json("bad")})}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"candidates", Json::array({Json{{"content", "bad"}}})}}).hasValue());
  REQUIRE(
      !gen::decodeChunk<Json>(Json{{"candidates", Json::array({Json{{"content", {{"parts", "bad"}}}}})}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"promptFeedback", "bad"}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"promptFeedback", {{"blockReason", 1}}}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"usageMetadata", "bad"}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"modelVersion", 1}}).hasValue());
  REQUIRE(!gen::decodeChunk<Json>(Json{{"responseId", nullptr}}).hasValue());
}

TEST_CASE("Gemini metadata tracking overwrites present fields and retains absent ones", "[gemini-content]") {
  gen::UsageMetadata firstUsage;
  firstUsage.promptTokenCount = 5;
  gen::Metadata state{firstUsage, std::optional<std::string>("STOP"), std::optional<std::string>("m1"),
                      std::optional<std::string>("r1")};

  gen::Chunk<Json> silent;
  silent.candidates = std::vector<gen::Chunk<Json>::Candidate>{gen::Chunk<Json>::Candidate{}};
  const auto retained = gen::track(state, silent);
  REQUIRE(retained.usage.has_value());
  REQUIRE(retained.usage->promptTokenCount == 5.0);
  REQUIRE(retained.finishReason == std::optional<std::string>("STOP"));
  REQUIRE(retained.modelVersion == std::optional<std::string>("m1"));
  REQUIRE(retained.responseId == std::optional<std::string>("r1"));

  gen::Chunk<Json> emptyCandidates;
  emptyCandidates.candidates = std::vector<gen::Chunk<Json>::Candidate>{};
  REQUIRE(gen::track(state, emptyCandidates).finishReason == std::optional<std::string>("STOP"));

  gen::UsageMetadata secondUsage;
  secondUsage.promptTokenCount = 9;
  gen::Chunk<Json> update;
  gen::Chunk<Json>::Candidate candidate;
  candidate.finishReason = "MAX_TOKENS";
  update.candidates = std::vector<Candidate>{candidate};
  update.usageMetadata = secondUsage;
  update.modelVersion = "m2";
  update.responseId = "r2";
  const auto replaced = gen::track(state, update);
  REQUIRE(replaced.usage.has_value());
  REQUIRE(replaced.usage->promptTokenCount == 9.0);
  REQUIRE(replaced.finishReason == std::optional<std::string>("MAX_TOKENS"));
  REQUIRE(replaced.modelVersion == std::optional<std::string>("m2"));
  REQUIRE(replaced.responseId == std::optional<std::string>("r2"));

  gen::Chunk<Json> secondCandidate;
  gen::Chunk<Json>::Candidate noReason;
  gen::Chunk<Json>::Candidate withReason;
  withReason.finishReason = "SAFETY";
  secondCandidate.candidates = std::vector<Candidate>{noReason, withReason};
  const auto firstOnly = gen::track(state, secondCandidate);
  REQUIRE(firstOnly.finishReason == std::optional<std::string>("STOP"));
}

TEST_CASE("Gemini blocked and content-filtered responses map to AI errors", "[gemini-content]") {
  const std::string frame = R"({"error":{"status":"SAFETY"}})";
  gen::Chunk<Json> blockedChunk;
  blockedChunk.promptFeedback = gen::Chunk<Json>::PromptFeedback{"SAFETY", "bad prompt"};
  const auto blocked = gen::blocked("Google", blockedChunk, frame);
  REQUIRE(blocked.has_value());
  REQUIRE(blocked->message() == "Google blocked the request (SAFETY): bad prompt");
  REQUIRE(blocked->code() == std::optional<std::string>("SAFETY"));
  REQUIRE(!blocked->partial.has_value());
  const auto &filter = std::get<schema::ContentFilter>(blocked->reason);
  REQUIRE(filter.message == "Google blocked the request (SAFETY): bad prompt");
  REQUIRE(filter.body == std::optional<std::string>(frame));
  REQUIRE(filter.code == std::optional<std::string>("SAFETY"));

  gen::Chunk<Json> blockedNoMessage;
  blockedNoMessage.promptFeedback = gen::Chunk<Json>::PromptFeedback{"PROHIBITED_CONTENT", std::nullopt};
  const auto withoutMessage = gen::blocked("Google", blockedNoMessage, frame);
  REQUIRE(withoutMessage.has_value());
  REQUIRE(withoutMessage->message() == "Google blocked the request (PROHIBITED_CONTENT)");

  gen::Chunk<Json> noBlock;
  REQUIRE(!gen::blocked("Google", noBlock, frame).has_value());
  noBlock.promptFeedback = gen::Chunk<Json>::PromptFeedback{std::nullopt, "no reason"};
  REQUIRE(!gen::blocked("Google", noBlock, frame).has_value());

  const std::vector<std::string> reasons = {"IMAGE_SAFETY",  "RECITATION", "SAFETY",          "BLOCKLIST",
                                            "PROHIBITED_CONTENT", "SPII", "MODEL_ARMOR",   "IMAGE_PROHIBITED_CONTENT",
                                            "IMAGE_RECITATION", "LANGUAGE"};
  for (const auto &reason : reasons) REQUIRE(gen::contentFiltered(reason));
  REQUIRE(!gen::contentFiltered("STOP"));
  REQUIRE(!gen::contentFiltered("MAX_TOKENS"));
  REQUIRE(!gen::contentFiltered(std::nullopt));

  gen::Chunk<Json> stoppedFiltered;
  gen::Chunk<Json>::Candidate filteredCandidate;
  filteredCandidate.finishReason = "SAFETY";
  stoppedFiltered.candidates = std::vector<Candidate>{filteredCandidate};
  const auto stopped = gen::stopped("Google", stoppedFiltered, frame, "partial text");
  REQUIRE(stopped.has_value());
  REQUIRE(stopped->message() == "Google withheld its output (SAFETY)");
  REQUIRE(stopped->code() == std::optional<std::string>("SAFETY"));
  REQUIRE(!stopped->partial.has_value());

  gen::Chunk<Json> truncated;
  gen::Chunk<Json>::Candidate lengthCandidate;
  lengthCandidate.finishReason = "MAX_TOKENS";
  truncated.candidates = std::vector<Candidate>{lengthCandidate};
  const auto incomplete = gen::stopped("Google", truncated, frame, "partial text");
  REQUIRE(incomplete.has_value());
  REQUIRE(incomplete->message() == "Google stopped at its output token limit (MAX_TOKENS)");
  const auto &reason = std::get<schema::Incomplete>(incomplete->reason);
  REQUIRE(reason.body == std::optional<std::string>(frame));
  REQUIRE(reason.finish.reason == schema::FinishReason::length);
  REQUIRE(reason.finish.detail == std::nullopt);
  REQUIRE(reason.finish.raw == std::optional<std::string>("MAX_TOKENS"));
  REQUIRE(incomplete->partial.has_value());
  REQUIRE(incomplete->partial->text == "partial text");

  gen::Chunk<Json> normal;
  gen::Chunk<Json>::Candidate stopCandidate;
  stopCandidate.finishReason = "STOP";
  normal.candidates = std::vector<Candidate>{stopCandidate};
  REQUIRE(!gen::stopped("Google", normal, frame, "partial text").has_value());
  REQUIRE(!gen::stopped("Google", gen::Chunk<Json>{}, frame, "partial text").has_value());
  gen::Chunk<Json> withoutReason;
  withoutReason.candidates = std::vector<Candidate>{gen::Chunk<Json>::Candidate{}};
  REQUIRE(!gen::stopped("Google", withoutReason, frame, "partial text").has_value());
}

TEST_CASE("Gemini generate usage combines prompt, cache, reasoning and modality counts", "[gemini-content]") {
  REQUIRE(!gen::usage(std::nullopt).has_value());

  const auto empty = gen::usage(gen::UsageMetadata{});
  REQUIRE(empty.has_value());
  REQUIRE(!empty->inputTokens.has_value());
  REQUIRE(!empty->outputTokens.has_value());
  REQUIRE(!empty->nonCachedInputTokens.has_value());
  REQUIRE(!empty->cacheReadInputTokens.has_value());
  REQUIRE(!empty->reasoningTokens.has_value());
  REQUIRE(!empty->totalTokens.has_value());
  REQUIRE(!empty->cost.has_value());
  REQUIRE(!empty->image.has_value());
  REQUIRE(!empty->audio.has_value());
  REQUIRE(!empty->video.has_value());
  REQUIRE(empty->native == Json{{"google", Json::object()}});

  const Json metadataJson = {
      {"promptTokenCount", 10},
      {"toolUsePromptTokenCount", 2},
      {"cachedContentTokenCount", 4},
      {"candidatesTokenCount", 7},
      {"thoughtsTokenCount", 3},
      {"totalTokenCount", 25},
      {"cost", 0.5},
      {"promptTokensDetails", Json::array({{{"modality", "image"}, {"tokenCount", 2}},
                                           {{"modality", "audio"}, {"tokenCount", 1}},
                                           {{"modality", "video"}, {"tokenCount", 3}}})},
      {"candidatesTokensDetails", Json::array({{{"modality", "AUDIO"}, {"tokenCount", 7}}})},
  };
  const auto metadata = lazycode::schema::decodeValue<gen::UsageMetadata>(metadataJson);
  const auto usage = gen::usage(metadata);
  REQUIRE(usage.has_value());
  REQUIRE(usage->inputTokens == 12.0);
  REQUIRE(usage->outputTokens == 10.0);
  REQUIRE(usage->nonCachedInputTokens == 8.0);
  REQUIRE(usage->cacheReadInputTokens == 4.0);
  REQUIRE(usage->reasoningTokens == 3.0);
  REQUIRE(usage->totalTokens == 25.0);
  REQUIRE(usage->cost.has_value());
  REQUIRE(usage->cost->usd == 0.5);
  REQUIRE(usage->cost->source == schema::Usage::Cost::Source::provider);
  REQUIRE(usage->native == Json{{"google", lazycode::schema::encodeValue(metadata)}});

  REQUIRE(usage->image.has_value());
  REQUIRE(usage->image->input.has_value());
  REQUIRE(usage->image->input->tokens == 2.0);
  REQUIRE(!usage->image->output.has_value());
  REQUIRE(usage->audio.has_value());
  REQUIRE(usage->audio->input.has_value());
  REQUIRE(usage->audio->input->tokens == 1.0);
  REQUIRE(usage->audio->output.has_value());
  REQUIRE(usage->audio->output->tokens == 7.0);
  REQUIRE(usage->video.has_value());
  REQUIRE(usage->video->input.has_value());
  REQUIRE(usage->video->input->tokens == 3.0);
  REQUIRE(!usage->video->output.has_value());

  const Json clampedJson = {
      {"promptTokenCount", 3},
      {"cachedContentTokenCount", 10},
      {"thoughtsTokenCount", 2},
      {"cost", 0},
  };
  const auto clamped = gen::usage(lazycode::schema::decodeValue<gen::UsageMetadata>(clampedJson));
  REQUIRE(clamped.has_value());
  REQUIRE(clamped->inputTokens == 3.0);
  REQUIRE(!clamped->outputTokens.has_value());
  REQUIRE(clamped->reasoningTokens == 2.0);
  REQUIRE(clamped->nonCachedInputTokens == 0.0);
  REQUIRE(clamped->totalTokens == 3.0);
  REQUIRE(clamped->cost.has_value());
  REQUIRE(clamped->cost->usd == 0.0);
  REQUIRE(clamped->cost->source == schema::Usage::Cost::Source::provider);

  const auto directModality = gen::modalityUsage(gen::ModalityTokenCounts{{"TEXT", 9}}, std::nullopt);
  REQUIRE(!directModality.image.has_value());
  REQUIRE(!directModality.audio.has_value());
  REQUIRE(!directModality.video.has_value());
}

TEST_CASE("Gemini native metadata, paths and framing", "[gemini-content]") {
  REQUIRE(gen::nativeMetadata(gen::Metadata{}) == Json{{"google", Json::object()}});
  const gen::Metadata state{std::nullopt, std::optional<std::string>("STOP"), std::optional<std::string>("m1"),
                            std::optional<std::string>("r1")};
  REQUIRE(gen::nativeMetadata(state) ==
          Json{{"google", {{"finishReason", "STOP"}, {"modelVersion", "m1"}, {"responseId", "r1"}}}});
  const gen::Metadata partial{std::nullopt, std::nullopt, std::optional<std::string>("m2"), std::nullopt};
  REQUIRE(gen::nativeMetadata(partial) == Json{{"google", {{"modelVersion", "m2"}}}});

  REQUIRE(gen::path("gemini-2.5-flash", route::media_protocol::Mode::generate) ==
          "/models/gemini-2.5-flash:generateContent");
  REQUIRE(gen::path("gemini-2.5-flash", route::media_protocol::Mode::stream) ==
          "/models/gemini-2.5-flash:streamGenerateContent?alt=sse");

  const std::string documentBody = R"({"candidates":[]})";
  auto documentBytes =
      lazycode::util::fromArray<std::string, schema::AIError>(std::vector<std::string>{documentBody});
  auto documentFrames = gen::frames(std::move(documentBytes), route::media_protocol::Mode::generate);
  auto documentCollected = runAwaitable(lazycode::util::runCollect(std::move(documentFrames)));
  REQUIRE(documentCollected.hasValue());
  REQUIRE(documentCollected.value() == std::vector<std::string>{documentBody});

  auto sseBytes = lazycode::util::fromArray<std::string, schema::AIError>(
      std::vector<std::string>{"data: {\"text\":\"a\"}\n\n", "data: {\"text\":\"b\"}\n\ndata: [DONE]\n\n"});
  auto sseFrames = gen::frames(std::move(sseBytes), route::media_protocol::Mode::stream);
  auto sseCollected = runAwaitable(lazycode::util::runCollect(std::move(sseFrames)));
  REQUIRE(sseCollected.hasValue());
  REQUIRE(sseCollected.value() == std::vector<std::string>{"{\"text\":\"a\"}", "{\"text\":\"b\"}"});
}

TEST_CASE("Gemini tool media and media parts choose references or inline data", "[gemini-content]") {
  using FileContent = lazycode::schema::tool::FileContent;

  const auto gsVideo = gen::toolMedia(FileContent{"gs://bucket/clip.mp4", "video/mp4", std::nullopt});
  REQUIRE(gsVideo == media::ref("google", "gs://bucket/clip.mp4", "video/mp4"));

  const auto gsImage = gen::toolMedia(FileContent{"gs://bucket/image.png", "image/png", std::nullopt});
  REQUIRE(gsImage.kind() == media::Kind::image);
  REQUIRE(gsImage.mediaType == "image/png");
  REQUIRE(std::holds_alternative<media::UrlSource>(gsImage.source));
  REQUIRE(std::get<media::UrlSource>(gsImage.source).url == "gs://bucket/image.png");

  const auto httpsVideo = gen::toolMedia(FileContent{"https://example.test/clip.mp4", "video/mp4", std::nullopt});
  REQUIRE(httpsVideo.kind() == media::Kind::video);
  REQUIRE(httpsVideo.mediaType == "video/mp4");
  REQUIRE(std::holds_alternative<media::UrlSource>(httpsVideo.source));
  REQUIRE(std::get<media::UrlSource>(httpsVideo.source).url == "https://example.test/clip.mp4");

  const auto httpsVideoPart = gen::mediaPart("gemini-route", httpsVideo);
  REQUIRE(httpsVideoPart.hasValue());
  REQUIRE(std::holds_alternative<gen::FileData>(httpsVideoPart.value()));
  REQUIRE(std::get<gen::FileData>(httpsVideoPart.value()) ==
          gen::FileData{"video/mp4", "https://example.test/clip.mp4"});

  const auto upperVideo = gen::mediaPart("gemini-route", media::url("HTTPS://Example.test/clip.mp4", "video/mp4"));
  REQUIRE(upperVideo.hasValue());
  REQUIRE(std::get<gen::FileData>(upperVideo.value()) ==
          gen::FileData{"video/mp4", "HTTPS://Example.test/clip.mp4"});

  const auto gsUrlVideo = gen::mediaPart("gemini-route", media::url("gs://bucket/clip.mp4", "video/mp4"));
  REQUIRE(!gsUrlVideo.hasValue());
  REQUIRE(gsUrlVideo.error().message() ==
          "gemini-route requires inline media (bytes or base64); url sources must be materialized first");

  const auto googleVideoRef = gen::mediaPart("gemini-route", media::ref("google", "files/video-1", "video/mp4"));
  REQUIRE(googleVideoRef.hasValue());
  REQUIRE(std::get<gen::FileData>(googleVideoRef.value()) == gen::FileData{"video/mp4", "files/video-1"});

  const auto googleImageRef = gen::mediaPart("gemini-route", media::ref("google", "files/image-1", "image/png"));
  REQUIRE(googleImageRef.hasValue());
  REQUIRE(std::get<gen::FileData>(googleImageRef.value()) == gen::FileData{"image/png", "files/image-1"});

  const auto otherRef = gen::mediaPart("gemini-route", media::ref("openai", "file-1", "image/png"));
  REQUIRE(!otherRef.hasValue());
  REQUIRE(otherRef.error().message() ==
          "gemini-route requires inline media (bytes or base64); ref sources must be materialized first");

  const auto httpsImage = gen::mediaPart("gemini-route", media::url("https://example.test/image.png", "image/png"));
  REQUIRE(!httpsImage.hasValue());
  REQUIRE(httpsImage.error().message() ==
          "gemini-route requires inline media (bytes or base64); url sources must be materialized first");

  const std::vector<uint8_t> raw = {1, 2, 3};
  const auto inlineBytes = gen::mediaPart("gemini-route", media::bytes(raw, "IMAGE/PNG"));
  REQUIRE(inlineBytes.hasValue());
  REQUIRE(std::holds_alternative<gen::InlineData>(inlineBytes.value()));
  REQUIRE(std::get<gen::InlineData>(inlineBytes.value()) ==
          gen::InlineData{"image/png", lazycode::util::bytesToBase64(raw)});

  const auto inlineBase64 = gen::mediaPart("gemini-route", media::base64("AQID", "IMAGE/PNG"));
  REQUIRE(inlineBase64.hasValue());
  REQUIRE(std::get<gen::InlineData>(inlineBase64.value()) == gen::InlineData{"image/png", "AQID"});

  const auto inlineVideo = gen::mediaPart("gemini-route", media::base64("AQID", "video/mp4"));
  REQUIRE(inlineVideo.hasValue());
  REQUIRE(std::get<gen::InlineData>(inlineVideo.value()) == gen::InlineData{"video/mp4", "AQID"});

  const auto documentRef = gen::mediaPart("gemini-route", media::ref("google", "files/doc-1", "application/pdf"));
  REQUIRE(documentRef.hasValue());
  REQUIRE(std::get<gen::FileData>(documentRef.value()) == gen::FileData{"application/pdf", "files/doc-1"});
}

TEST_CASE("Gemini embedding values and usage metadata codecs", "[gemini-content]") {
  const auto values = lazycode::schema::decodeValue<emb::Values>(Json{{"values", Json::array({0.1, 0.2, 0.3})}});
  REQUIRE(values.values == std::vector<double>{0.1, 0.2, 0.3});
  REQUIRE(lazycode::schema::encodeValue(values) == Json{{"values", Json::array({0.1, 0.2, 0.3})}});
  REQUIRE(lazycode::schema::decodeValue<emb::Values>(Json{{"values", Json::array()}}).values.empty());
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::Values>(Json::object()), lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::Values>(Json{{"values", "bad"}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::Values>(Json{{"values", Json::array({"x"})}}),
                    lazycode::schema::DecodeFailure);

  const Json input = {
      {"promptTokenCount", 5},
      {"promptTokenDetails", Json::array({{{"modality", "TEXT"}, {"tokenCount", 5}}, {{"modality", "IMAGE"}}})},
      {"extra", {{"a", 1}}},
  };
  const auto decoded = lazycode::schema::decodeValue<emb::UsageMetadata>(input);
  REQUIRE(decoded.promptTokenCount == 5.0);
  REQUIRE(decoded.promptTokenDetails.has_value());
  REQUIRE(decoded.promptTokenDetails->size() == 2);
  REQUIRE((*decoded.promptTokenDetails)[0] == gen::ModalityTokenCount{"TEXT", 5});
  REQUIRE((*decoded.promptTokenDetails)[1] == gen::ModalityTokenCount{"IMAGE", std::nullopt});
  REQUIRE(decoded.rest == Json{{"extra", {{"a", 1}}}});
  REQUIRE(lazycode::schema::encodeValue(decoded) == input);

  const auto malformed = lazycode::schema::decodeValue<emb::UsageMetadata>(
      Json{{"promptTokenCount", 2}, {"promptTokenDetails", "bad"}, {"x", 1}});
  REQUIRE(!malformed.promptTokenDetails.has_value());
  REQUIRE(malformed.rest == Json{{"x", 1}});
  REQUIRE(lazycode::schema::encodeValue(malformed) == Json{{"promptTokenCount", 2}, {"x", 1}});

  const auto nullDetails =
      lazycode::schema::decodeValue<emb::UsageMetadata>(Json{{"promptTokenDetails", nullptr}});
  REQUIRE(!nullDetails.promptTokenDetails.has_value());
  REQUIRE(!nullDetails.promptTokenCount.has_value());

  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::UsageMetadata>(Json{{"promptTokenCount", nullptr}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::UsageMetadata>(Json{{"promptTokenCount", "5"}}),
                    lazycode::schema::DecodeFailure);
  REQUIRE_THROWS_AS(lazycode::schema::decodeValue<emb::UsageMetadata>(Json("bad")),
                    lazycode::schema::DecodeFailure);
}

TEST_CASE("Gemini embedding usage, config and content lower to wire shapes", "[gemini-content]") {
  REQUIRE(!emb::usage(std::nullopt).has_value());
  REQUIRE(!emb::usage(emb::UsageMetadata{}).has_value());

  emb::UsageMetadata metadata;
  metadata.promptTokenCount = 5;
  metadata.promptTokenDetails = gen::ModalityTokenCounts{
      {"TEXT", 4}, {"image", 2}, {"AUDIO", 1}, {"video", 3}};
  const auto usage = emb::usage(metadata);
  REQUIRE(usage.has_value());
  REQUIRE(usage->inputTokens == 5.0);
  REQUIRE(!usage->outputTokens.has_value());
  REQUIRE(!usage->totalTokens.has_value());
  REQUIRE(!usage->native.has_value());
  REQUIRE(usage->image.has_value());
  REQUIRE(usage->image->input.has_value());
  REQUIRE(usage->image->input->tokens == 2.0);
  REQUIRE(!usage->image->output.has_value());
  REQUIRE(usage->audio.has_value());
  REQUIRE(usage->audio->input.has_value());
  REQUIRE(usage->audio->input->tokens == 1.0);
  REQUIRE(usage->video.has_value());
  REQUIRE(usage->video->input.has_value());
  REQUIRE(usage->video->input->tokens == 3.0);

  embedding::Request request;
  REQUIRE(emb::config(request) == Json::object());
  request.inputType = "query";
  REQUIRE(emb::config(request) == Json{{"taskType", "RETRIEVAL_QUERY"}});
  request.inputType = "document";
  REQUIRE(emb::config(request) == Json{{"taskType", "RETRIEVAL_DOCUMENT"}});
  request.inputType = "other";
  request.dimensions = 256;
  REQUIRE(emb::config(request) == Json{{"outputDimensionality", 256.0}});
  request.inputType = "query";
  request.native = Json{{"taskType", "CUSTOM"}, {"title", "doc"}};
  REQUIRE(emb::config(request) ==
          Json{{"taskType", "CUSTOM"}, {"outputDimensionality", 256.0}, {"title", "doc"}});

  const auto text = emb::content("gemini-route", embedding::Value{"hello"});
  REQUIRE(text.hasValue());
  REQUIRE(text.value().parts == std::vector<Json>{Json{{"text", "hello"}}});

  const std::vector<uint8_t> raw = {1, 2, 3};
  const auto inlineContent =
      emb::content("gemini-route", embedding::Value{media::bytes(raw, "IMAGE/PNG")});
  REQUIRE(inlineContent.hasValue());
  REQUIRE(inlineContent.value().parts ==
          std::vector<Json>{Json{{"inlineData",
                                  {{"mimeType", "image/png"}, {"data", lazycode::util::bytesToBase64(raw)}}}}});

  const auto refContent =
      emb::content("gemini-route", embedding::Value{media::ref("google", "files/1", "image/png")});
  REQUIRE(refContent.hasValue());
  REQUIRE(refContent.value().parts ==
          std::vector<Json>{Json{{"fileData", {{"mimeType", "image/png"}, {"fileUri", "files/1"}}}}});

  const auto rejectedContent =
      emb::content("gemini-route", embedding::Value{media::ref("openai", "file-1", "image/png")});
  REQUIRE(!rejectedContent.hasValue());
  REQUIRE(rejectedContent.error().message() ==
          "gemini-route requires inline media (bytes or base64); ref sources must be materialized first");
}
