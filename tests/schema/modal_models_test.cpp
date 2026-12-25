#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "platform/http_client.hpp"
#include "schema/modal_models.hpp"
#include "../support/http_test_server.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::modal_models;

namespace {

model::Info templateModel(const std::string &id) {
  auto info = model::defaultInfo("modal", id);
  info.name = id + " catalog";
  info.family = "catalog-family";
  return info;
}

template <class T>
T driveHttp(asio::io_context &context, asio::awaitable<T> work) {
  auto future = asio::co_spawn(context, std::move(work), asio::use_future);
  context.run();
  return future.get();
}

}  // namespace

TEST_CASE("maps live Modal models onto catalog templates", "[modal]") {
  asio::io_context context;
  std::string seenTarget;
  std::string seenAuthorization;
  const std::string payload = R"({"data":[
    {
      "id":"live-model","base_model_id":"base-model","name":"Live Model",
      "input_modalities":["text","image"],"output_modalities":["text"],
      "context_length":128000,"max_output_length":8192,
      "pricing":{"prompt":"0.000001","completion":0.000002,"input_cache_read":"0.0000002"},
      "supported_sampling_parameters":["temperature"],
      "supported_features":["tools","reasoning"],
      "reasoning_options":[{"type":"effort","values":["low","high",null]}],
      "interleaved":{"field":"reasoning_content"}
    },
    {"id":"standalone","context_length":64000},
    {"id":"malformed","context_length":"huge"}
  ]})";
  TestServer server(context, [&](std::string request) -> asio::awaitable<std::string> {
    const auto parsed = parseRequest(request);
    seenTarget = parsed.target;
    seenAuthorization = parsed.header("authorization").value_or("");
    co_return respond(200, payload, {{"Content-Type", "application/json"}});
  });

  const auto base = templateModel("base-model");
  const auto stale = templateModel("stale");
  const std::string baseURL = server.origin() + "/v1";
  lazycode::platform::HttpClient client(context.get_executor());
  auto result = driveHttp(context, get(client, baseURL, "test-key", {base, stale}));
  REQUIRE(result.hasValue());
  CHECK(seenTarget == "/v1/models");
  CHECK(seenAuthorization == "Bearer test-key");

  const auto &models = result.value();
  CHECK(models.find("stale") == models.end());
  CHECK(models.find("malformed") == models.end());

  const auto live = models.find("live-model");
  REQUIRE(live != models.end());
  const auto &model = live->second;
  CHECK(model.name == "Live Model");
  CHECK(model.family == "catalog-family");
  CHECK(model.providerID == "modal");
  CHECK(model.modelID == "live-model");
  CHECK(model.package == "@opencode/ai/providers/openai-compatible");
  REQUIRE(model.settings.has_value());
  CHECK(model.settings->rest.at("baseURL").get<std::string>() == baseURL);
  CHECK(model.settings->rest.at("provider").get<std::string>() == "modal");
  REQUIRE(model.compatibility.has_value());
  CHECK(model.compatibility->reasoningField == "reasoning_content");
  CHECK(model.capabilities.tools);
  CHECK(model.capabilities.input == std::vector<std::string>{"text", "image"});
  CHECK(model.capabilities.output == std::vector<std::string>{"text"});
  REQUIRE(model.cost.size() == 1);
  CHECK(model.cost[0].input == 1.0);
  CHECK(model.cost[0].output == 2.0);
  CHECK(std::abs(model.cost[0].cache.read - 0.2) < 1e-10);
  CHECK(model.cost[0].cache.write == 0.0);
  CHECK(model.limit.context == 128000);
  CHECK(model.limit.output == 8192);
  REQUIRE(model.variants.size() == 3);
  CHECK(model.variants[0].id == "low");
  CHECK(model.variants[1].id == "high");
  CHECK(model.variants[2].id == "none");
  REQUIRE(model.variants[0].settings.has_value());
  CHECK(model.variants[0].settings->rest.at("reasoningEffort").get<std::string>() == "low");
  CHECK(model.status == "active");

  const auto standalone = models.find("standalone");
  REQUIRE(standalone != models.end());
  const auto &fresh = standalone->second;
  CHECK(fresh.name == "standalone");
  CHECK_FALSE(fresh.family.has_value());
  CHECK(fresh.capabilities.tools);
  CHECK(fresh.capabilities.input == std::vector<std::string>{"text"});
  CHECK(fresh.capabilities.output == std::vector<std::string>{"text"});
  CHECK(fresh.variants.empty());
  CHECK(fresh.limit.context == 64000);
  CHECK(fresh.limit.output == 0);
}

TEST_CASE("keeps template cost and limits when the proxy omits them", "[modal]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_return respond(200, R"({"data":[{"id":"sparse","hugging_face_id":"hf-base"}]})");
  });

  auto base = templateModel("hf-base");
  model::Cost templateCost;
  templateCost.input = 5;
  templateCost.output = 10;
  templateCost.cache.read = 1;
  templateCost.cache.write = 2;
  base.cost = {templateCost};
  base.limit = model::Info::Limit{1000, 500, 250};

  lazycode::platform::HttpClient client(context.get_executor());
  auto result = driveHttp(context, get(client, server.origin(), "test-key", {base}));
  REQUIRE(result.hasValue());
  const auto found = result.value().find("sparse");
  REQUIRE(found != result.value().end());
  const auto &model = found->second;
  CHECK(model.name == "hf-base catalog");
  REQUIRE(model.cost.size() == 1);
  CHECK(model.cost[0].input == 5);
  CHECK(model.cost[0].output == 10);
  CHECK(model.cost[0].cache.read == 1);
  CHECK(model.cost[0].cache.write == 2);
  CHECK(model.limit.context == 1000);
  CHECK(model.limit.input == 500);
  CHECK(model.limit.output == 250);
}

TEST_CASE("throws on proxy failure so the plugin can fail soft", "[modal]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_return respond(500, "nope");
  });
  lazycode::platform::HttpClient client(context.get_executor());
  auto result = driveHttp(context, get(client, server.origin(), "test-key", std::vector<model::Info>{}));
  CHECK_FALSE(result.hasValue());
}

TEST_CASE("tolerantly decodes Modal snapshots and derives overlays and variants", "[modal]") {
  // Envelope is strict; entries are decoded independently.
  REQUIRE_THROWS_AS(decodeSnapshot(Json::parse("[]")), DecodeFailure);
  REQUIRE_THROWS_AS(decodeSnapshot(Json::parse("{}")), DecodeFailure);
  REQUIRE_THROWS_AS(decodeSnapshot(Json::parse(R"({"data":null})")), DecodeFailure);
  REQUIRE_THROWS_AS(decodeSnapshot(Json::parse(R"({"data":{}})")), DecodeFailure);
  const auto snapshot = decodeSnapshot(Json::parse(R"({"data":[
    {"id":"a","extra":1},
    {"id":"b","name":null},
    {"id":"c","pricing":null},
    {"id":"d","supported_features":["tools"]},
    {"name":"missing-id"},
    42
  ]})"));
  REQUIRE(snapshot.size() == 2);
  CHECK(snapshot[0].id == "a");
  CHECK(snapshot[1].id == "d");

  // Invalid optional shapes reject the whole entry.
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","context_length":"huge"})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","input_modalities":["text",1]})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","pricing":{"prompt":false}})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","reasoning_options":[{"type":"other","values":[]}]})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","reasoning_options":[{"type":"effort","values":[1]}]})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","interleaved":{"field":"other"}})")).has_value());
  CHECK_FALSE(decodeModel(Json::parse(R"({"id":"m","interleaved":true,"base_model_id":7})")).has_value());
  const auto parsed = decodeModel(Json::parse(
      R"({"id":"m","interleaved":true,"reasoning_options":[{"type":"effort","values":["low",null,"low","none"]}],"context_length":10})"));
  REQUIRE(parsed.has_value());
  REQUIRE(parsed->reasoning_options.has_value());
  CHECK(parsed->reasoning_options->at(0).values ==
        std::vector<std::optional<std::string>>{"low", std::nullopt, "low", "none"});
  CHECK(std::get<bool>(*parsed->interleaved) == true);

  auto previous = templateModel("tpl");
  previous.capabilities.tools = true;
  previous.capabilities.input = {"text", "image"};
  previous.capabilities.temperature = true;
  previous.compatibility = model_compatibility::Compatibility{};
  previous.compatibility->reasoningField = "old";
  previous.compatibility->streamUsage = true;
  previous.settings = model::Settings{};
  previous.settings->encoding = provider::Encoding::gzip;
  previous.settings->rest["keep"] = 1;
  previous.settings->rest["baseURL"] = "old";
  model::Variant prior;
  prior.id = "prior";
  previous.variants = {prior};
  previous.cost = {model::Cost{std::nullopt, 5, 9, model::CostCache{1, 2}}};
  previous.limit = model::Info::Limit{1000, 77, 250};

  const auto modelOf = [](const char *text) {
    auto parsedModel = decodeModel(Json::parse(text));
    REQUIRE(parsedModel.has_value());
    return *parsedModel;
  };
  const RemoteModel booleanInterleaved = modelOf(
      R"({"id":"m1","base_model_id":"tpl","name":"","supported_features":["vision"],"interleaved":false,
          "reasoning_options":[{"type":"effort","values":["low",null,"low","none"]}],
          "pricing":{"prompt":"abc","completion":"","input_cache_read":0.5},
          "context_length":10.9,"max_output_length":-1})");
  const RemoteModel fieldInterleaved = modelOf(
      R"({"id":"m2","hugging_face_id":"tpl","interleaved":{"field":"reasoning"},"reasoning_options":[],
          "pricing":{"prompt":"0x10","completion":1,"input_cache_read":"Infinity"}})");
  const RemoteModel minimal = modelOf(R"({"id":"m3","base_model_id":"tpl"})");
  const auto derived = derive("https://modal.example/v1", {booleanInterleaved, fieldInterleaved, minimal}, {previous});

  const auto &first = derived.at("m1");
  CHECK(first.name == "");
  CHECK(first.family == "catalog-family");
  CHECK(first.compatibility->streamUsage.has_value());
  CHECK(first.compatibility->reasoningField == "old");
  CHECK_FALSE(first.capabilities.tools);
  CHECK(first.capabilities.input == std::vector<std::string>{"text", "image"});
  CHECK_FALSE(first.capabilities.temperature.has_value());
  REQUIRE(first.settings.has_value());
  CHECK(first.settings->encoding == provider::Encoding::gzip);
  CHECK(first.settings->rest.at("keep").get<int>() == 1);
  CHECK(first.settings->rest.at("baseURL").get<std::string>() == "https://modal.example/v1");
  CHECK(first.settings->rest.at("provider").get<std::string>() == "modal");
  REQUIRE(first.variants.size() == 2);
  CHECK(first.variants[0].id == "low");
  CHECK(first.variants[1].id == "none");
  CHECK(first.cost[0].input == 5);
  CHECK(first.cost[0].output == 0);
  CHECK(first.cost[0].cache.read == 500'000);
  CHECK(first.cost[0].cache.write == 2);
  CHECK(first.limit.context == 10);
  CHECK(first.limit.input == 77);
  CHECK(first.limit.output == 250);

  const auto &second = derived.at("m2");
  CHECK(second.compatibility->reasoningField == "reasoning");
  CHECK_FALSE(second.compatibility->streamUsage.has_value());
  CHECK(second.variants.empty());
  CHECK(second.cost[0].input == 16'000'000);
  CHECK(second.cost[0].output == 1'000'000);
  CHECK(second.cost[0].cache.read == 1);
  CHECK(second.cost[0].cache.write == 2);

  const auto &third = derived.at("m3");
  CHECK(third.compatibility->reasoningField == "old");
  CHECK(third.variants.size() == 1);
  CHECK(third.variants[0].id == "prior");
  CHECK(third.limit.context == 1000);
  CHECK(third.limit.output == 250);
}
