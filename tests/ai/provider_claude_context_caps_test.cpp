#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "ai/provider_claude_context_caps.hpp"

using namespace lazycode::ai::provider_plugin::claude_context_caps;
using lazycode::schema::model::Info;
using Limit = Info::Limit;

namespace {

Info model(const std::string &providerID, const std::string &id, const std::string &family,
           std::int64_t context, std::int64_t output = 64'000,
           std::optional<std::int64_t> input = std::nullopt) {
  Info out = lazycode::schema::model::defaultInfo(providerID, id);
  out.family = family;
  out.limit = Limit{.context = context, .input = input, .output = output};
  return out;
}

}  // namespace

TEST_CASE("computes the effective input window from model limits") {
  CHECK(inputWindow(Limit{.context = 1'000'000, .input = 400'000, .output = 64'000}) == 400'000);
  CHECK(inputWindow(Limit{.context = 200'000, .input = 400'000, .output = 64'000}) == 200'000);
  CHECK(inputWindow(Limit{.context = 200'000, .input = std::nullopt, .output = 64'000}) == 200'000);
  CHECK(inputWindow(Limit{.context = 0, .input = 150'000, .output = 64'000}) == 150'000);
  CHECK(inputWindow(Limit{.context = 0, .input = std::nullopt, .output = 0}) == 0);
  CHECK(inputWindow(Limit{.context = 200'000, .input = 0, .output = 64'000}) == 200'000);
}

TEST_CASE("caps Claude models above 432k across providers and preserves output limits") {
  Catalog catalog;
  catalog.providers["anthropic"]["claude-opus-5-5"] =
      model("anthropic", "claude-opus-5-5", "claude-opus", 1'000'000);
  catalog.providers["openrouter"]["anthropic/claude-sonnet-5"] =
      model("openrouter", "anthropic/claude-sonnet-5", "claude-sonnet", 1'000'000);
  catalog.providers["anthropic"]["claude-haiku-5"] =
      model("anthropic", "claude-haiku-5", "claude-haiku", 200'000);
  catalog.providers["anthropic"]["claude-sonnet-5"] =
      model("anthropic", "claude-sonnet-5", "claude-sonnet", 1'000'000, 64'000, 400'000);
  catalog.providers["openrouter"]["google/gemini-4-neon"] =
      model("openrouter", "google/gemini-4-neon", "gemini", 1'000'000);

  applyPlugin(catalog);

  const auto &opus = catalog.providers.at("anthropic").at("claude-opus-5-5").limit;
  CHECK(opus.context == 432'000);
  CHECK_FALSE(opus.input.has_value());
  CHECK(opus.output == 64'000);

  const auto &openrouterSonnet = catalog.providers.at("openrouter").at("anthropic/claude-sonnet-5").limit;
  CHECK(openrouterSonnet.context == 432'000);
  CHECK_FALSE(openrouterSonnet.input.has_value());
  CHECK(openrouterSonnet.output == 64'000);

  const auto &haiku = catalog.providers.at("anthropic").at("claude-haiku-5").limit;
  CHECK(haiku.context == 200'000);
  CHECK(haiku.output == 64'000);

  const auto &inputLimited = catalog.providers.at("anthropic").at("claude-sonnet-5").limit;
  CHECK(inputLimited.context == 1'000'000);
  CHECK(inputLimited.input == std::optional<std::int64_t>(400'000));
  CHECK(inputLimited.output == 64'000);

  const auto &gemini = catalog.providers.at("openrouter").at("google/gemini-4-neon").limit;
  CHECK(gemini.context == 1'000'000);
  CHECK(gemini.output == 64'000);
}

TEST_CASE("leaves absent, non-Claude and boundary-window models untouched") {
  Catalog catalog;
  catalog.providers["openrouter"]["anthropic/claude-haiku-5"] =
      model("openrouter", "anthropic/claude-haiku-5", "claude-haiku", 200'000);
  catalog.providers["other"]["upper-case"] = model("other", "upper-case", "Claude", 1'000'000);
  catalog.providers["other"]["plain"] = model("other", "plain", "", 1'000'000);
  catalog.providers["other"]["exact"] = model("other", "exact", "claude-exact", 432'000);
  catalog.providers["other"]["zero-context"] =
      model("other", "zero-context", "claude-zero", 0, 64'000, 500'000);
  catalog.providers["other"]["zero-input"] =
      model("other", "zero-input", "claude-zero-input", 1'000'000, 64'000, 0);

  const Info beforeAbsent = catalog.providers["openrouter"]["anthropic/claude-haiku-5"];
  applyPlugin(catalog);

  CHECK_FALSE(catalog.providers.at("openrouter").contains("anthropic/claude-sonnet-5"));
  const auto &untouched = catalog.providers.at("openrouter").at("anthropic/claude-haiku-5");
  CHECK(untouched.family == beforeAbsent.family);
  CHECK(untouched.limit.context == beforeAbsent.limit.context);
  CHECK(untouched.limit.input == beforeAbsent.limit.input);
  CHECK(untouched.limit.output == beforeAbsent.limit.output);
  CHECK(catalog.providers.at("other").at("upper-case").limit.context == 1'000'000);
  CHECK(catalog.providers.at("other").at("plain").limit.context == 1'000'000);
  CHECK(catalog.providers.at("other").at("exact").limit.context == 432'000);
  CHECK(catalog.providers.at("other").at("zero-context").limit.context == 432'000);
  CHECK(catalog.providers.at("other").at("zero-context").limit.input == std::optional<std::int64_t>(500'000));
  CHECK(catalog.providers.at("other").at("zero-input").limit.context == 432'000);
  CHECK(catalog.providers.at("other").at("zero-input").limit.input == std::optional<std::int64_t>(0));
  CHECK(catalog.providers.at("other").at("zero-input").limit.output == 64'000);
}
