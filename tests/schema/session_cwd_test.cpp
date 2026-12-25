#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/session_cwd.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::session_cwd;

namespace {

Metadata metadata() {
  return Metadata{
      {"$opencode_experimental_cwd",
       Json{{"absolute", "/work/project"}, {"environment", Json{{"id", "machine-1"}}}}},
      {"owner", "host"},
      {"flag", true},
  };
}

environment::Place place(const std::string &absolute, const std::string &environment) {
  return environment::Place{absolute, environment::Place::Environment{environment}};
}

}  // namespace

TEST_CASE("SessionCwdStore reads and strips stored cwd metadata", "[session-cwd]") {
  CHECK(readStored(std::nullopt) == Stored{});
  CHECK(readStored(Metadata{}) == Stored{std::nullopt, Metadata{}});
  CHECK(readStored(Metadata{{"owner", "host"}}) == Stored{std::nullopt, Metadata{{"owner", "host"}}});

  const auto extracted = readStored(metadata());
  REQUIRE(extracted.cwd);
  CHECK(*extracted.cwd == place("/work/project", "machine-1"));
  REQUIRE(extracted.metadata);
  CHECK(*extracted.metadata == Metadata{{"owner", "host"}, {"flag", true}});

  const auto onlyStored = readStored(Metadata{{"$opencode_experimental_cwd", Json{
                                                  {"absolute", "/only"},
                                                  {"environment", Json{{"id", "local"}}},
                                              }}});
  REQUIRE(onlyStored.cwd);
  CHECK(onlyStored.cwd->absolute == "/only");
  CHECK_FALSE(onlyStored.metadata);

  const auto invalidOnly = readStored(Metadata{{"$opencode_experimental_cwd", Json{{"absolute", "/missing-env"}}}});
  CHECK_FALSE(invalidOnly.cwd);
  CHECK_FALSE(invalidOnly.metadata);

  const auto invalidWithRest = readStored(Metadata{
      {"$opencode_experimental_cwd", "not-an-object"},
      {"owner", "host"},
  });
  CHECK_FALSE(invalidWithRest.cwd);
  REQUIRE(invalidWithRest.metadata);
  CHECK(*invalidWithRest.metadata == Metadata{{"owner", "host"}});

  const auto nullStored = readStored(Metadata{{"$opencode_experimental_cwd", nullptr}, {"owner", "host"}});
  CHECK_FALSE(nullStored.cwd);
  REQUIRE(nullStored.metadata);
  CHECK(*nullStored.metadata == Metadata{{"owner", "host"}});
}

TEST_CASE("SessionCwdStore writes and removes stored cwd while preserving metadata", "[session-cwd]") {
  CHECK_FALSE(writeStored(std::nullopt, std::nullopt));
  CHECK(writeStored(Metadata{}, std::nullopt) == std::optional<Metadata>{Metadata{}});
  const Metadata untouched{{"owner", "host"}};
  CHECK(writeStored(untouched, std::nullopt) == untouched);
  CHECK_FALSE(writeStored(Metadata{{"$opencode_experimental_cwd", "old"}}, std::nullopt));
  CHECK(writeStored(Metadata{{"$opencode_experimental_cwd", "old"}, {"owner", "host"}}, std::nullopt) ==
        std::optional<Metadata>{{{"owner", "host"}}});

  const auto written = writeStored(std::nullopt, place("/only", "machine-2"));
  REQUIRE(written);
  CHECK((*written).size() == 1);
  CHECK((*written).at("$opencode_experimental_cwd") ==
        Json{{"absolute", "/only"}, {"environment", Json{{"id", "machine-2"}}}});

  const auto replaced = writeStored(metadata(), place("/new", "local"));
  REQUIRE(replaced);
  CHECK((*replaced).size() == 3);
  CHECK((*replaced).at("$opencode_experimental_cwd") ==
        Json{{"absolute", "/new"}, {"environment", Json{{"id", "local"}}}});
  CHECK((*replaced).at("owner") == "host");
  CHECK((*replaced).at("flag") == true);

  const auto roundTrip = readStored(replaced);
  REQUIRE(roundTrip.cwd);
  CHECK(*roundTrip.cwd == place("/new", "local"));
  REQUIRE(roundTrip.metadata);
  CHECK(*roundTrip.metadata == Metadata{{"owner", "host"}, {"flag", true}});

  const Metadata withNulls{{"$opencode_experimental_cwd", "old"}, {"nil", nullptr}, {"list", Json::array({1, 2})}};
  const auto preserved = writeStored(withNulls, std::nullopt);
  REQUIRE(preserved);
  CHECK(preserved->contains("nil"));
  CHECK(preserved->at("nil").is_null());
  CHECK(preserved->at("list") == Json::array({1, 2}));
}

TEST_CASE("SessionCwd formats and describes paths by environment identity", "[session-cwd]") {
  const Resolved local{"/work/project", environment::Place::Environment{"local"}};
  CHECK(format(local, "/work/project/src", "local") == "/work/project/src");
  CHECK(describe(local, "local") == Described{"/work/project", std::nullopt});

  const Resolved remote{"/work/project", environment::Place::Environment{"machine-1"}};
  CHECK(format(remote, "/work/project/src", "local") == "machine-1:/work/project/src");
  CHECK(describe(remote, "local") == Described{"machine-1:/work/project", std::string("machine-1")});
  CHECK(format(remote, "/work/project/src", "machine-1") == "/work/project/src");
  CHECK(describe(remote, "machine-1") == Described{"/work/project", std::nullopt});
}
