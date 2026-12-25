#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/provider_openai_subscription.hpp"

using lazycode::schema::DecodeFailure;
using lazycode::schema::Json;
using namespace lazycode::schema::provider_openai_subscription;

namespace {

using Tiers = std::map<std::string, std::vector<std::string>>;

Json modelJson(const std::string &slug, const std::string &visibility, bool supported,
               std::optional<std::vector<std::string>> tiers = std::nullopt) {
  Json out = {{"slug", slug}, {"visibility", visibility}, {"supported_in_api", supported}};
  if (tiers) {
    Json values = Json::array();
    for (const auto &id : *tiers) values.push_back(Json{{"id", id}});
    out["service_tiers"] = std::move(values);
  }
  return out;
}

}  // namespace

TEST_CASE("OpenAI subscription allowed matches base listing and speed tiers", "[provider-openai-subscription]") {
  CHECK(speeds() == std::map<std::string, std::string>{{"fast", "priority"}, {"ultrafast", "ultrafast"}});

  const Tiers listed = {{"gpt-6.2-sol", {"priority", "flex"}}, {"gpt-6.2-ultra", {"ultrafast"}}, {"empty", {}}};

  // Base model listed with or without tiers is allowed; without modelID the id
  // itself is the base, so a suffixed id is only allowed when modelID names a
  // listed base and the id starts with `<base>-`.
  CHECK(allowed(listed, ModelRef{"gpt-6.2-sol", std::nullopt}));
  CHECK(allowed(listed, ModelRef{"gpt-6.2-sol", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK(allowed(listed, ModelRef{"empty", std::nullopt}));
  CHECK_FALSE(allowed(listed, ModelRef{"display-id", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-fast", std::nullopt}));

  // Suffix must be a known speed and offered by the account for that base.
  CHECK(allowed(listed, ModelRef{"gpt-6.2-sol-fast", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK(allowed(listed, ModelRef{"gpt-6.2-ultra-ultrafast", std::optional<std::string>{"gpt-6.2-ultra"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-ultrafast", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-pro", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-flex", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"empty-fast", std::optional<std::string>{"empty"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol-fast", std::optional<std::string>{"mr"}}));

  // Unlisted bases, prefixes that merely start with a listed id, and empty listings.
  CHECK_FALSE(allowed(listed, ModelRef{"missing", std::nullopt}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-sol2-fast", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(listed, ModelRef{"gpt-6.2-solx", std::optional<std::string>{"gpt-6.2-sol"}}));
  CHECK_FALSE(allowed(Tiers{}, ModelRef{"gpt-6.2-sol", std::nullopt}));
  CHECK_FALSE(allowed(Tiers{}, ModelRef{"gpt-6.2-sol-fast", std::optional<std::string>{"gpt-6.2-sol"}}));

  // A base containing a dash resolves suffixes relative to the full base.
  const Tiers dashed = {{"m-1", {"priority"}}};
  CHECK(allowed(dashed, ModelRef{"m-1-fast", std::optional<std::string>{"m-1"}}));
  CHECK_FALSE(allowed(dashed, ModelRef{"m-1-fast-fast", std::optional<std::string>{"m-1"}}));
  CHECK_FALSE(allowed(dashed, ModelRef{"m-1-fast", std::nullopt}));
}

TEST_CASE("OpenAI subscription listed decoding is strict and filters visible models", "[provider-openai-subscription]") {
  const Json body = Json::object(
      {{"models", Json::array({
                     modelJson("hidden", "hide", true, std::vector<std::string>{"priority"}),
                     modelJson("blocked", "list", false, std::vector<std::string>{"priority"}),
                     modelJson("gpt-6.2-sol", "list", true, std::vector<std::string>{"ultrafast", "priority", "priority"}),
                     modelJson("gpt-6.2-mini", "list", true),
                 })}});

  const ListedResponse decoded = parseListed(body);
  CHECK(decoded.models.size() == 4);
  CHECK(decoded.models[0].slug == "hidden");
  CHECK(decoded.models[0].visibility == "hide");
  CHECK(decoded.models[0].supported_in_api);
  REQUIRE(decoded.models[0].service_tiers.has_value());
  CHECK(*decoded.models[0].service_tiers == std::vector<ServiceTier>{{"priority"}});
  CHECK_FALSE(decoded.models[3].service_tiers.has_value());

  const auto result = listedModels(decoded);
  REQUIRE(result.hasValue());
  // Tiers are sorted (duplicates retained, matching JS toSorted on the mapped ids).
  CHECK(result.value() == Tiers{{"gpt-6.2-mini", {}}, {"gpt-6.2-sol", {"priority", "priority", "ultrafast"}}});

  // Duplicate slugs keep the last entry, as Object.fromEntries does.
  const ListedResponse duplicate = parseListed(Json::object(
      {{"models", Json::array({modelJson("same", "list", true, std::vector<std::string>{"priority"}),
                               modelJson("same", "list", true, std::vector<std::string>{"ultrafast"})})}}));
  const auto duplicateResult = listedModels(duplicate);
  REQUIRE(duplicateResult.hasValue());
  CHECK(duplicateResult.value() == Tiers{{"same", {"ultrafast"}}});

  // Empty visible set and empty models array fail with the upstream message.
  const ListedResponse empty = parseListed(Json{{"models", Json::array()}});
  const auto emptyResult = listedModels(empty);
  REQUIRE_FALSE(emptyResult.hasValue());
  CHECK(emptyResult.error() == "The account lists no models");

  const ListedResponse hidden = parseListed(Json::object(
      {{"models", Json::array({modelJson("a", "hide", true), modelJson("b", "list", false)})}}));
  const auto hiddenResult = listedModels(hidden);
  REQUIRE_FALSE(hiddenResult.hasValue());
  CHECK(hiddenResult.error() == "The account lists no models");

  // Strict schema checks: missing/wrong top-level, fields, optional null, tier shape.
  CHECK_THROWS_AS(parseListed(Json::array()), DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json::object()), DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", "nope"}}), DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({5})}}), DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({{{"visibility", "list"},
                                                           {"supported_in_api", true}}})}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({{{"slug", 5},
                                                           {"visibility", "list"},
                                                           {"supported_in_api", true}}})}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({{{"slug", "a"},
                                                           {"visibility", "list"},
                                                           {"supported_in_api", "yes"}}})}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({Json{{"slug", "a"},
                                                               {"visibility", "list"},
                                                               {"supported_in_api", true},
                                                               {"service_tiers", nullptr}}})}}),
                  DecodeFailure);
  CHECK_THROWS_AS(parseListed(Json{{"models", Json::array({Json{{"slug", "a"},
                                                               {"visibility", "list"},
                                                               {"supported_in_api", true},
                                                               {"service_tiers", Json::array({Json{{"id", 1}}})}}})}}),
                  DecodeFailure);

  // Extra properties are ignored, matching Effect Schema's default excess handling.
  const ListedResponse extras = parseListed(Json{{"extra", true},
                                                 {"models", Json::array({Json{{"slug", "a"},
                                                                              {"visibility", "list"},
                                                                              {"supported_in_api", true},
                                                                              {"extra", false}}})}});
  CHECK(extras.models.size() == 1);
  CHECK(extras.models[0].slug == "a");
}
