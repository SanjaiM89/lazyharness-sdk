#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <stdexcept>
#include <string>

#include "schema/model.hpp"
#include "schema/provider.hpp"

using namespace lazycode::schema;
namespace mdl = lazycode::schema::model;
namespace prov = lazycode::schema::provider;

TEST_CASE("parses model references with optional variants", "[model]") {
  const mdl::Ref variant = mdl::parseRef("openrouter/openai/gpt-5#high");
  REQUIRE(variant.providerID == "openrouter");
  REQUIRE(variant.id == "openai/gpt-5");
  REQUIRE(variant.variant == std::optional<std::string>("high"));

  const mdl::Ref standard = mdl::parseRef("anthropic/claude-sonnet");
  REQUIRE(standard.providerID == "anthropic");
  REQUIRE(standard.id == "claude-sonnet");
  REQUIRE_FALSE(standard.variant.has_value());
}

TEST_CASE("rejects malformed model references", "[model]") {
  REQUIRE_THROWS_AS(mdl::parseRef("gpt-5"), std::invalid_argument);
  REQUIRE_THROWS_AS(mdl::parseRef("openai/gpt-5#"), std::invalid_argument);
  REQUIRE_THROWS_AS(mdl::parseRef("openai/gpt-5#high#extra"), std::invalid_argument);
}

TEST_CASE("accepts suggested and custom fields", "[model]") {
  for (const char *field : {"reasoning", "reasoning_content", "reasoning_text", "vendor_reasoning"}) {
    REQUIRE(decodeSync<std::string>(Json(field)) == field);
  }
}

TEST_CASE("decodes model compatibility overrides", "[model]") {
  const auto empty = decodeSync<model_compatibility::Compatibility>(Json::object());
  REQUIRE_FALSE(empty.reasoningField.has_value());
  REQUIRE_FALSE(empty.requireReasoning.has_value());

  const auto decoded = decodeSync<model_compatibility::Compatibility>(Json{
      {"reasoningField", "vendor_reasoning"},
      {"requireReasoning", true},
      {"maxTokensField", "max_completion_tokens"},
      {"requireFinishReason", false},
      {"requireAssistantAfterTool", true},
      {"requireSignature", false},
  });
  REQUIRE(decoded.reasoningField == std::optional<std::string>("vendor_reasoning"));
  REQUIRE(decoded.requireReasoning == std::optional<bool>(true));
  REQUIRE(decoded.maxTokensField ==
          std::optional<model_compatibility::MaxTokensField>(model_compatibility::MaxTokensField::max_completion_tokens));
  REQUIRE(decoded.requireFinishReason == std::optional<bool>(false));
  REQUIRE(decoded.requireAssistantAfterTool == std::optional<bool>(true));
  REQUIRE(decoded.requireSignature == std::optional<bool>(false));
}

TEST_CASE("keeps capability overrides that gate protocol features", "[model]") {
  for (const bool supportsEffortUpdates : {false, true}) {
    const auto decoded = decodeSync<model_compatibility::Compatibility>(
        Json{{"supportsEffortUpdates", supportsEffortUpdates}, {"supportsThinkingBlockBinding", true}});
    REQUIRE(decoded.supportsEffortUpdates == std::optional<bool>(supportsEffortUpdates));
    REQUIRE(decoded.supportsThinkingBlockBinding == std::optional<bool>(true));
  }
}

TEST_CASE("omits undefined protocol capability overrides when encoded", "[model]") {
  model_compatibility::Compatibility value;
  value.supportsEffortUpdates = std::nullopt;
  value.supportsThinkingBlockBinding = std::nullopt;
  REQUIRE(encode(value) == Json::object());
}

TEST_CASE("provider compaction policy is a typed setting", "[model]") {
  mdl::Info model = mdl::defaultInfo(prov::ids::openai, "gpt-5.4-mini");
  model.settings = mdl::Settings{};
  const Json encoded = encode(model);
  REQUIRE(encoded["settings"] == Json::object());

  Json input = encoded;
  input["settings"] = Json{{"compaction", Json{{"type", "native"}}}};
  const mdl::Info decoded = decodeSync<mdl::Info>(input);
  REQUIRE(decoded.settings->compaction == std::optional<prov::Compaction>(prov::Compaction::native));

  REQUIRE(decodeSync<prov::Compaction>(Json{{"type", "summary"}}) == prov::Compaction::summary);
  REQUIRE_THROWS(decodeSync<prov::Compaction>(Json{{"type", "automatic"}}));
}

TEST_CASE("uses practical token limits for unknown models", "[model]") {
  const mdl::Info model = mdl::defaultInfo("custom", "gpt-5.6");
  REQUIRE(model.limit.context == 200000);
  REQUIRE(model.limit.output == 32000);
  REQUIRE_FALSE(model.limit.input.has_value());
}

TEST_CASE("omits undefined realtime fields when encoded", "[model]") {
  mdl::Realtime value;
  value.protocol = "openai-realtime";
  REQUIRE(encode(value) == Json{{"protocol", "openai-realtime"}});

  const mdl::Realtime decoded = decodeSync<mdl::Realtime>(
      Json{{"protocol", "openai-realtime"}, {"transports", Json::array({"websocket"})}, {"auth", "none"}});
  REQUIRE(decoded.transports ==
          std::optional<std::vector<mdl::RealtimeTransport>>(std::vector{mdl::RealtimeTransport::websocket}));
  REQUIRE(decoded.auth == std::optional<mdl::RealtimeAuth>(mdl::RealtimeAuth::none));

  REQUIRE_THROWS(decodeSync<mdl::RealtimeAuth>(Json("invalid")));
}

TEST_CASE("preserves provider-specific model options", "[model]") {
  const mdl::Settings settings = decodeSync<mdl::Settings>(Json{{"providerOption", true}});
  REQUIRE(settings.rest.at("providerOption") == true);
}
