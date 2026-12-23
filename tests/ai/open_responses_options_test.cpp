#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/utils/open_responses_options.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/options.hpp"

namespace {

namespace options = lazycode::ai::protocols::utils::open_responses_options;
namespace schema = lazycode::ai::schema;
namespace route = lazycode::ai::route;

using Json = lazycode::schema::Json;

route::Request withNative(Json native) {
  route::Request out;
  out.native = std::move(native);
  return out;
}

}  // namespace

TEST_CASE("decodes the typed OpenAI options", "[open-responses-options]") {
  const auto decoded = options::decode(Json::parse(R"({
    "store": true,
    "metadata": {"a": "1"},
    "safetyIdentifier": "safe",
    "streamOptions": {"includeObfuscation": true},
    "topLogprobs": 3,
    "reasoningEffort": "high",
    "reasoningSummary": "concise",
    "include": ["reasoning.encrypted_content"],
    "textVerbosity": "low",
    "serviceTier": "flex",
    "truncation": "disabled",
    "allowedTools": {"toolNames": ["read"], "mode": "required"},
    "maxToolCalls": 2,
    "parallelToolCalls": false
  })"));
  REQUIRE(decoded.store == std::optional<bool>(true));
  const std::optional<std::map<std::string, std::string>> metadata = std::map<std::string, std::string>{{"a", "1"}};
  REQUIRE(decoded.metadata == metadata);
  REQUIRE(decoded.safetyIdentifier == std::optional<std::string>("safe"));
  REQUIRE(decoded.streamOptions->includeObfuscation == std::optional<bool>(true));
  REQUIRE(decoded.topLogprobs == std::optional<double>(3));
  REQUIRE(decoded.reasoningEffort == std::optional<std::string>("high"));
  REQUIRE(decoded.reasoningSummary == std::optional<std::string>("concise"));
  const std::optional<std::vector<std::string>> include = std::vector<std::string>{"reasoning.encrypted_content"};
  REQUIRE(decoded.include == include);
  REQUIRE(decoded.textVerbosity == std::optional<std::string>("low"));
  REQUIRE(decoded.serviceTier == std::optional<std::string>("flex"));
  REQUIRE(decoded.truncation == std::optional<std::string>("disabled"));
  REQUIRE(decoded.allowedTools->mode == std::optional<std::string>("required"));
  REQUIRE(decoded.maxToolCalls == std::optional<double>(2));
  REQUIRE(decoded.parallelToolCalls == std::optional<bool>(false));
}

TEST_CASE("drops malformed options one at a time", "[open-responses-options]") {
  const auto decoded = options::decode(Json::parse(R"({
    "store": true,
    "topLogprobs": 21,
    "reasoningSummary": "verbose",
    "truncation": "sometimes",
    "metadata": {"a": 1},
    "include": ["ok", 2],
    "allowedTools": {"toolNames": ["read"], "mode": "bogus"},
    "maxToolCalls": 1.5
  })"));
  REQUIRE(decoded.store == std::optional<bool>(true));
  REQUIRE(!decoded.topLogprobs);
  REQUIRE(!decoded.reasoningSummary);
  REQUIRE(!decoded.truncation);
  REQUIRE(!decoded.metadata);
  REQUIRE(!decoded.include);
  REQUIRE(!decoded.allowedTools->mode);
  REQUIRE(!decoded.maxToolCalls);
}

TEST_CASE("resolves include and allowed tools", "[open-responses-options]") {
  auto emptyInclude = options::resolve(withNative(Json{{"include", Json::array()}}));
  REQUIRE(!emptyInclude.include);

  Json noToolNames = Json::object();
  noToolNames["allowedTools"] = Json{{"toolNames", Json::array()}};
  auto noNames = options::resolve(withNative(noToolNames));
  REQUIRE(!noNames.allowedTools);

  Json names = Json::array();
  names.push_back("read");
  Json native = Json::object();
  native["allowedTools"] = Json{{"toolNames", names}};
  auto defaultMode = options::resolve(withNative(native));
  REQUIRE(defaultMode.allowedTools->mode == std::optional<std::string>("auto"));

  route::Request none;
  REQUIRE(options::resolve(none) == options::Options{});
}
