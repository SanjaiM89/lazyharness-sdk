#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/codec.hpp"
#include "schema/project.hpp"

using lazycode::schema::DecodeFailure;
using lazycode::schema::Json;
using lazycode::schema::decode;
using lazycode::schema::decodeValue;
using lazycode::schema::encodeValue;
using lazycode::schema::project::Vcs;

TEST_CASE("project schema Vcs codec validates driver name and preserves store path", "[project-schema]") {
  const Vcs decoded = decodeValue<Vcs>(Json{{"type", "git"}, {"store", "/work/project/.git"}});
  CHECK(decoded.type == "git");
  CHECK(decoded.store == "/work/project/.git");
  CHECK(encodeValue(decoded) == Json{{"type", "git"}, {"store", "/work/project/.git"}});

  const Vcs roundTrip = decodeValue<Vcs>(encodeValue(decoded));
  CHECK(roundTrip == decoded);

  for (const char *valid : {"git", "hg", "jj.v2", "a_b-c9"}) {
    CHECK(decodeValue<Vcs>(Json{{"type", valid}, {"store", "relative/path"}}).type == valid);
  }

  for (const char *invalid : {"", "Git", "1git", ".git", "git/svn", "git svn", "git!"}) {
    CHECK_THROWS_AS(decodeValue<Vcs>(Json{{"type", invalid}, {"store", "/store"}}), DecodeFailure);
  }

  CHECK_THROWS_AS(decodeValue<Vcs>(Json{{"store", "/store"}}), DecodeFailure);
  CHECK_THROWS_AS(decodeValue<Vcs>(Json{{"type", "git"}}), DecodeFailure);
  CHECK_THROWS_AS(decodeValue<Vcs>(Json{{"type", 1}, {"store", "/store"}}), DecodeFailure);
  CHECK_THROWS_AS(decodeValue<Vcs>(Json{{"type", "git"}, {"store", nullptr}}), DecodeFailure);
  CHECK_THROWS_AS(decodeValue<Vcs>(Json::array()), DecodeFailure);

  const auto missingStore = decode<Vcs>(Json{{"type", "git"}});
  REQUIRE_FALSE(missingStore.hasValue());
  CHECK(missingStore.error().message().find("store") != std::string::npos);
  const auto badType = decode<Vcs>(Json{{"type", "GIT"}, {"store", "/store"}});
  REQUIRE_FALSE(badType.hasValue());
  CHECK(badType.error().message().find("type") != std::string::npos);
}
