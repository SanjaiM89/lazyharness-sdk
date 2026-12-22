#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/event.hpp"
#include "schema/event_log.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::event;

TEST_CASE("definition is pure", "[event]") {
  const std::vector<Definition> definitions = inventory({});
  ephemeral(Input{.type = "test.pure", .schema = {field<std::string>("value")}});
  REQUIRE(definitions.empty());
}

TEST_CASE("latest selection is independent of declaration order", "[event]") {
  const Definition historical = durable(Input{
      .type = "test.versioned",
      .durable = DurableInfo{.version = 1, .aggregate = "id"},
      .schema = {field<std::string>("id")},
  });
  const Definition current = durable(Input{
      .type = "test.versioned",
      .durable = DurableInfo{.version = 2, .aggregate = "id"},
      .schema = {field<std::string>("id"), field<std::string>("value")},
  });
  REQUIRE(latest({historical, current}).at(current.type()) == current);
  REQUIRE(latest({current, historical}).at(current.type()) == current);
}

TEST_CASE("durable definitions are indexed by type and version", "[event]") {
  const Definition definition = durable(Input{
      .type = "test.durable",
      .durable = DurableInfo{.version = 1, .aggregate = "id"},
      .schema = {field<std::string>("id")},
  });
  REQUIRE(durableMap({definition}).at("test.durable.1") == definition);
}

TEST_CASE("synced marker encodes the captured watermark", "[event]") {
  const Json withSeq = encode(event_log::Synced{"ses_test", 1});
  REQUIRE(withSeq == Json({{"type", "log.synced"}, {"aggregateID", "ses_test"}, {"seq", 1}}));
  const Json withoutSeq = encode(event_log::Synced{"ses_test", std::nullopt});
  REQUIRE(withoutSeq == Json({{"type", "log.synced"}, {"aggregateID", "ses_test"}}));
}
