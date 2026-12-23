#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/cache_policy.hpp"
#include "ai/effort_updates.hpp"
#include "ai/model.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "request_eq.hpp"

using lazycode::test::sameRequest;

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace effort_updates = lazycode::ai::effort_updates;
namespace cache_policy = lazycode::ai::cache_policy;
namespace route = lazycode::ai::route;

model::Model languageModel(std::optional<std::function<bool(const route::Request &)>> supportsEffort = std::nullopt,
                           bool explicitCache = false) {
  api::LanguageApi value;
  value.name = "messages";
  value.wire = std::make_shared<api::LanguageWire>();
  if (supportsEffort) value.wire->protocol.supportsEffortUpdates = std::move(*supportsEffort);
  schema::Capabilities capabilities;
  if (explicitCache) {
    schema::Capabilities::Cache cache;
    cache.explicit_ = std::variant<bool, schema::Capabilities::CacheExplicit>(true);
    capabilities.cache = std::variant<bool, schema::Capabilities::Cache>(cache);
  }
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "claude-opus-5";
  out.provider = "anthropic";
  out.language = model::LanguageFields{.api = value, .capabilities = capabilities};
  return out;
}

route::Request makeRequest(const model::Model &value, std::vector<schema::Message> messages) {
  route::Request out;
  out.model = value;
  out.messages = std::move(messages);
  return out;
}

schema::Message effortMarker(std::optional<std::string> effort, std::optional<std::string> previous = std::nullopt) {
  return schema::effort(effort, previous);
}

std::vector<schema::Message> conversation() {
  return {schema::user("Before."), effortMarker("low", "high"), schema::user("After.")};
}

}  // namespace

TEST_CASE("keeps the request identity without markers and for protocols that lower them", "[effort-updates]") {
  const auto supported = languageModel([](const route::Request &) { return true; });
  const auto plain = makeRequest(supported, {schema::user("hi")});
  REQUIRE(sameRequest(effort_updates::applyEffortUpdates(plain), plain));

  auto marked = makeRequest(supported, conversation());
  marked.native = schema::NativeOptions{{"effort", "low"}};
  REQUIRE(sameRequest(effort_updates::applyEffortUpdates(marked), marked));
}

TEST_CASE("compiles markers away for protocols without per-message effort", "[effort-updates]") {
  const auto unsupported = languageModel();
  const auto withMarkers = makeRequest(unsupported, conversation());
  const auto withoutMarkers = makeRequest(unsupported, {schema::user("Before."), schema::user("After.")});
  REQUIRE(sameRequest(effort_updates::applyEffortUpdates(withMarkers), withoutMarkers));
}

TEST_CASE("resolves the first marker's previous effort when the last matches", "[effort-updates]") {
  const auto request = makeRequest(languageModel(), conversation());
  const auto resolved = effort_updates::resolveEffortUpdates(request, std::string("low"));
  REQUIRE(sameRequest(resolved.request, request));
  REQUIRE(resolved.effort == std::optional<std::string>("high"));
}

TEST_CASE("falls back to the plain effort when history drifted", "[effort-updates]") {
  const auto request = makeRequest(languageModel(), conversation());
  const auto resolved = effort_updates::resolveEffortUpdates(request, std::string("medium"));
  REQUIRE(resolved.request.messages.size() == 2);
  REQUIRE(resolved.effort == std::optional<std::string>("medium"));
}

TEST_CASE("walks the tail breakpoint back past a trailing effort marker", "[effort-updates]") {
  auto request = makeRequest(languageModel(std::nullopt, true),
                             {schema::user("first"), schema::assistant("reply"), schema::user("latest"),
                              effortMarker("low", "high")});
  request.cache = std::string("auto");
  const auto applied = cache_policy::applyCachePolicy(request);
  // The tail breakpoint lands on the latest user message, not the marker.
  REQUIRE(std::holds_alternative<schema::UserMessage>(applied.messages[2]));
  REQUIRE(std::get<schema::TextPart>(std::get<schema::UserMessage>(applied.messages[2]).content[0]).cache.has_value());
  const auto marker = effort_updates::effortUpdate(applied.messages[3]);
  REQUIRE(marker == std::optional<schema::EffortPart>(
                        schema::EffortPart{.effort = std::string("low"), .previous = std::string("high")}));
}
