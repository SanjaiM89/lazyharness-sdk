#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/utils/interactions_job.hpp"

using namespace lazycode::ai;
using namespace lazycode::ai::protocols::utils::interactions_job;
using lazycode::schema::decodeValue;
using lazycode::schema::encodeValue;
using Json = lazycode::schema::Json;

namespace {

Interaction sampleInteraction() {
  const Json document = Json::parse(R"({
    "id": "int_1",
    "status": "completed",
    "model": "gemini-3.8-flash",
    "ignored": 7,
    "steps": [
      {
        "type": "thought",
        "content": null,
        "ignored": "x"
      },
      {
        "type": "model_output",
        "content": [
          {"type": "text", "text": "hello"},
          {"type": "image", "data": "aGVsbG8=", "mime_type": "image/png", "uri": null},
          {"type": "text", "text": null}
        ]
      },
      {"type": "model_output"}
    ],
    "usage": {
      "total_input_tokens": 100,
      "total_output_tokens": 30,
      "total_thought_tokens": 10,
      "total_cached_tokens": 20,
      "input_tokens_by_modality": [
        {"modality": "text", "tokens": 100},
        {"modality": "image", "tokens": null}
      ],
      "output_tokens_by_modality": "malformed",
      "extra_usage": {"kept": true}
    },
    "errors": [
      {"code": "errors/content-blocked", "message": "  blocked by policy  "},
      {"code": null, "message": null},
      {"code": "bad-code", "message": "   ", "ignored": 1}
    ]
  })");
  return decodeValue<Interaction>(document);
}

}  // namespace

TEST_CASE("Interactions job decodes nullable interaction fields and ignores extras", "[interactions-job]") {
  const Interaction interaction = sampleInteraction();
  CHECK(interaction.id == "int_1");
  CHECK(interaction.status == "completed");
  CHECK(interaction.model == std::optional<std::string>("gemini-3.8-flash"));
  REQUIRE(interaction.steps.has_value());
  REQUIRE(interaction.steps->size() == 3);

  const Step &thought = (*interaction.steps)[0];
  CHECK(thought.type == "thought");
  CHECK_FALSE(thought.content.has_value());

  const Step &output = (*interaction.steps)[1];
  REQUIRE(output.content.has_value());
  REQUIRE(output.content->size() == 3);
  CHECK((*output.content)[0] == Content{.type = "text", .text = "hello"});
  CHECK((*output.content)[1] == Content{.type = "image", .data = "aGVsbG8=", .mime_type = "image/png"});
  CHECK((*output.content)[2] == Content{.type = "text"});

  REQUIRE(interaction.usage.has_value());
  const NativeUsage &usage = *interaction.usage;
  CHECK(usage.total_input_tokens == std::optional<double>(100));
  CHECK(usage.total_output_tokens == std::optional<double>(30));
  CHECK(usage.total_thought_tokens == std::optional<double>(10));
  CHECK(usage.total_cached_tokens == std::optional<double>(20));
  CHECK_FALSE(usage.total_tokens.has_value());
  REQUIRE(usage.input_tokens_by_modality.has_value());
  CHECK((*usage.input_tokens_by_modality)[0] == ModalityToken{"text", 100});
  CHECK((*usage.input_tokens_by_modality)[1] == ModalityToken{"image", std::nullopt});
  CHECK_FALSE(usage.output_tokens_by_modality.has_value());
  CHECK(usage.rest == Json{{"extra_usage", {{"kept", true}}}});

  REQUIRE(interaction.errors.has_value());
  REQUIRE(interaction.errors->size() == 3);
  CHECK((*interaction.errors)[0] == InteractionError{"errors/content-blocked", "  blocked by policy  "});
  CHECK((*interaction.errors)[1] == InteractionError{});
  CHECK((*interaction.errors)[2] == InteractionError{"bad-code", "   "});
}

TEST_CASE("Interactions job interaction encode omits absent values and keeps usage rest", "[interactions-job]") {
  const Interaction interaction = sampleInteraction();
  const Json encoded = encodeValue(interaction);
  CHECK_FALSE(encoded.contains("ignored"));
  CHECK_FALSE(encoded["steps"][0].contains("content"));
  CHECK_FALSE(encoded["steps"][1]["content"][1].contains("uri"));
  CHECK_FALSE(encoded["errors"][1].contains("code"));
  CHECK_FALSE(encoded["errors"][1].contains("message"));
  CHECK(encoded.contains("usage"));
  CHECK(encoded["usage"]["extra_usage"]["kept"] == true);
  CHECK_FALSE(encoded["usage"].contains("output_tokens_by_modality"));

  const Interaction roundTrip = decodeValue<Interaction>(encoded);
  CHECK(roundTrip == interaction);
}

TEST_CASE("Interactions job rejects invalid interaction field types", "[interactions-job]") {
  const Json missingStatus = Json{{"status", "completed"}};
  const Json missingId = Json{{"id", "i"}};
  const Json badSteps = Json{{"id", "i"}, {"status", "completed"}, {"steps", "bad"}};
  const Json badUsage = Json{{"id", "i"}, {"status", "completed"}, {"usage", 5}};
  const Json badErrors = Json{{"id", "i"}, {"status", "completed"}, {"errors", Json::array({5})}};
  const Json badContentText = Json{{"type", "text"}, {"text", 5}};
  const Json missingContentType = Json{{"text", "missing type"}};
  const Json badNativeUsage = Json{{"total_input_tokens", "100"}};
  const Json nullNativeUsage = Json{{"total_cached_tokens", nullptr}};
  CHECK_FALSE(lazycode::schema::decode<Interaction>(missingStatus).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Interaction>(missingId).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Interaction>(badSteps).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Interaction>(badUsage).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Interaction>(badErrors).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Content>(badContentText).hasValue());
  CHECK_FALSE(lazycode::schema::decode<Content>(missingContentType).hasValue());
  CHECK_FALSE(lazycode::schema::decode<NativeUsage>(badNativeUsage).hasValue());
  CHECK(lazycode::schema::decode<NativeUsage>(nullNativeUsage).hasValue());
}

TEST_CASE("Interactions job modality token decode is lenient for usage arrays", "[interactions-job]") {
  CHECK_FALSE(decodeModalityTokens(Json(nullptr)).has_value());
  CHECK_FALSE(decodeModalityTokens(Json("bad")).has_value());
  CHECK_FALSE(decodeModalityTokens(Json::array({Json{{"tokens", 1}}})).has_value());
  CHECK_FALSE(decodeModalityTokens(Json::array({Json{{"modality", "text"}, {"tokens", "x"}}})).has_value());
  REQUIRE(decodeModalityTokens(Json::array({Json{{"modality", "text"}, {"tokens", 3}}, Json{{"modality", "image"}}}))
              .has_value());
  CHECK(encodeValue(*decodeModalityTokens(
            Json::array({Json{{"modality", "text"}, {"tokens", 3}}, Json{{"modality", "image"}}}))) ==
        Json::array({Json{{"modality", "text"}, {"tokens", 3}}, Json{{"modality", "image"}}}));

  const NativeUsage usage = decodeValue<NativeUsage>(Json{
      {"input_tokens_by_modality", Json::array({Json{{"modality", "text"}, {"tokens", nullptr}}})},
      {"output_tokens_by_modality", Json::array({Json{{"bad", true}}})},
  });
  REQUIRE(usage.input_tokens_by_modality.has_value());
  CHECK((*usage.input_tokens_by_modality)[0] == ModalityToken{"text", std::nullopt});
  CHECK_FALSE(usage.output_tokens_by_modality.has_value());
}

TEST_CASE("Interactions job status and failure tables map provider states", "[interactions-job]") {
  CHECK(statusTable().size() == 10);
  CHECK(status("queued") == std::optional<std::string>("running"));
  CHECK(status("in_progress") == std::optional<std::string>("running"));
  CHECK(status("requires_continuation") == std::optional<std::string>("running"));
  CHECK(status("requires_action") == std::optional<std::string>("completed"));
  CHECK(status("completed") == std::optional<std::string>("completed"));
  CHECK(status("incomplete") == std::optional<std::string>("completed"));
  CHECK(status("idle") == std::optional<std::string>("completed"));
  CHECK(status("budget_exceeded") == std::optional<std::string>("completed"));
  CHECK(status("failed") == std::optional<std::string>("failed"));
  CHECK(status("cancelled") == std::optional<std::string>("cancelled"));
  CHECK_FALSE(status("unknown").has_value());

  CHECK(failureTable().size() == 6);
  CHECK(failure(std::optional<std::string>("INVALID_ARGUMENT")) == "InvalidRequest");
  CHECK(failure(std::optional<std::string>("FAILED_PRECONDITION")) == "InvalidRequest");
  CHECK(failure(std::optional<std::string>("OUT_OF_RANGE")) == "InvalidRequest");
  CHECK(failure(std::optional<std::string>("PERMISSION_DENIED")) == "Authentication");
  CHECK(failure(std::optional<std::string>("UNAUTHENTICATED")) == "Authentication");
  CHECK(failure(std::optional<std::string>("RESOURCE_EXHAUSTED")) == "RateLimit");
  CHECK(failure(std::nullopt) == "Provider");
  CHECK(failure(std::optional<std::string>("NOT_MAPPED")) == "Provider");
  CHECK(failure(std::optional<std::string>("content_blocked")) == "Provider");
}

TEST_CASE("Interactions job canonicalizes error codes from the last URI segment", "[interactions-job]") {
  CHECK_FALSE(errorCode(std::nullopt).has_value());
  CHECK_FALSE(errorCode(std::optional<std::string>("")).has_value());
  CHECK_FALSE(errorCode(std::optional<std::string>("   ")).has_value());
  CHECK_FALSE(errorCode(std::optional<std::string>("errors/")).has_value());
  CHECK(errorCode(std::optional<std::string>("RESOURCE_EXHAUSTED")) ==
        std::optional<std::string>("RESOURCE_EXHAUSTED"));
  CHECK(errorCode(std::optional<std::string>("google.rpc.Code.PERMISSION_DENIED")) ==
        std::optional<std::string>("GOOGLE.RPC.CODE.PERMISSION_DENIED"));
  CHECK(errorCode(std::optional<std::string>("https://example.test/status/PERMISSION_DENIED")) ==
        std::optional<std::string>("PERMISSION_DENIED"));
  CHECK(errorCode(std::optional<std::string>("errors/content-blocked")) ==
        std::optional<std::string>("CONTENT_BLOCKED"));
  CHECK(errorCode(std::optional<std::string>("  invalid-argument  ")) ==
        std::optional<std::string>("INVALID_ARGUMENT"));
  CHECK(errorCode(std::optional<std::string>("a/b/out-of-range/v1")) ==
        std::optional<std::string>("V1"));
  CHECK(failure(errorCode(std::optional<std::string>("errors/resource-exhausted"))) == "RateLimit");
}

TEST_CASE("Interactions job detects content blocking codes", "[interactions-job]") {
  CHECK(blocked({"CONTENT_BLOCKED"}));
  CHECK(blocked({"SAFETY"}));
  CHECK(blocked({"IMAGE_SAFETY"}));
  CHECK(blocked({"RECITATION"}));
  CHECK(blocked({"PROHIBITED_CONTENT"}));
  CHECK(blocked({"OTHER", "BLOCKLIST"}));
  CHECK_FALSE(blocked({}));
  CHECK_FALSE(blocked({"UNKNOWN"}));
  CHECK_FALSE(blocked({"safety"}));
  CHECK_FALSE(blocked({"content_blocked"}));
}

TEST_CASE("Interactions job reports trimmed error codes and messages", "[interactions-job]") {
  const Interaction interaction = sampleInteraction();
  const Reported report = reported(interaction);
  CHECK(report.codes == std::vector<std::string>{"CONTENT_BLOCKED", "BAD_CODE"});
  CHECK(report.messages == std::vector<std::string>{"blocked by policy"});
  CHECK(reported(Interaction{"i", "completed"}) == Reported{});
}

TEST_CASE("Interactions job maps native usage with inclusive output tokens and modalities", "[interactions-job]") {
  NativeUsage native;
  native.total_input_tokens = 100;
  native.total_output_tokens = 30;
  native.total_thought_tokens = 10;
  native.total_cached_tokens = 20;
  native.total_tokens = 175;
  native.input_tokens_by_modality = ModalityTokens{{"text", 100}, {"image", 10}, {"audio", std::nullopt}};
  native.output_tokens_by_modality = ModalityTokens{{"text", 30}, {"image", 5}, {"video", 0}};
  native.rest = Json{{"extra_usage", true}};

  const schema::Usage usage = toUsage(native, "google");
  CHECK(usage.inputTokens == std::optional<double>(100));
  CHECK(usage.nonCachedInputTokens == std::optional<double>(80));
  CHECK(usage.cacheReadInputTokens == std::optional<double>(20));
  CHECK(usage.outputTokens == std::optional<double>(40));
  CHECK(usage.reasoningTokens == std::optional<double>(10));
  CHECK(usage.totalTokens == std::optional<double>(175));
  REQUIRE(usage.image.has_value());
  REQUIRE(usage.image->input.has_value());
  REQUIRE(usage.image->output.has_value());
  CHECK(usage.image->input->tokens == std::optional<double>(10));
  CHECK(usage.image->output->tokens == std::optional<double>(5));
  CHECK_FALSE(usage.audio.has_value());
  CHECK_FALSE(usage.video.has_value());
  REQUIRE(usage.native.has_value());
  CHECK((*usage.native)["google"]["extra_usage"] == true);
  CHECK((*usage.native)["google"]["total_input_tokens"] == 100);
}

TEST_CASE("Interactions job usage totals fall back and clamp like shared token math", "[interactions-job]") {
  NativeUsage minimal;
  minimal.total_input_tokens = 5;
  minimal.total_cached_tokens = 20;
  const schema::Usage clamped = toUsage(minimal, "google");
  CHECK(clamped.nonCachedInputTokens == std::optional<double>(0));
  CHECK_FALSE(clamped.outputTokens.has_value());
  CHECK(clamped.totalTokens == std::optional<double>(5));
  REQUIRE(clamped.native.has_value());
  CHECK((*clamped.native)["google"] ==
        Json{{"total_input_tokens", 5}, {"total_cached_tokens", 20}});

  NativeUsage thoughtsOnly;
  thoughtsOnly.total_thought_tokens = 7;
  const schema::Usage output = toUsage(thoughtsOnly, "google");
  CHECK_FALSE(output.inputTokens.has_value());
  CHECK(output.outputTokens == std::optional<double>(7));
  CHECK(output.reasoningTokens == std::optional<double>(7));
  CHECK(output.totalTokens == std::optional<double>(7));

  NativeUsage fallbackTotal;
  fallbackTotal.total_input_tokens = 10;
  fallbackTotal.total_output_tokens = 4;
  fallbackTotal.total_thought_tokens = 1;
  const schema::Usage summed = toUsage(fallbackTotal, "google");
  CHECK(summed.outputTokens == std::optional<double>(5));
  CHECK(summed.totalTokens == std::optional<double>(15));
}

TEST_CASE("Interactions job extracts model output step content", "[interactions-job]") {
  const Interaction interaction = sampleInteraction();
  const std::vector<Content> outputs = modelOutputs(interaction);
  REQUIRE(outputs.size() == 3);
  CHECK(outputs[0] == Content{.type = "text", .text = "hello"});
  CHECK(outputs[1] == Content{.type = "image", .data = "aGVsbG8=", .mime_type = "image/png"});
  CHECK(outputs[2] == Content{.type = "text"});
  CHECK(modelOutputs(Interaction{"i", "completed"}).empty());
}

TEST_CASE("Interactions job paths encode tokens like encodeURIComponent", "[interactions-job]") {
  CHECK(itemPath("/interactions", "v1_abc") == "/interactions/v1_abc");
  CHECK(itemPath("/interactions", "a/b c?é") == "/interactions/a%2Fb%20c%3F%C3%A9");
  CHECK(itemPath("", "AZaz09-_.!~*'()") == "/AZaz09-_.!~*'()");
  CHECK(cancelPath("/interactions", "v1_abc") == "/interactions/v1_abc/cancel");
}
