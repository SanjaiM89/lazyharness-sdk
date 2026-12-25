#include <catch2/catch_test_macros.hpp>

#include "util/session_environment.hpp"

using lazycode::util::session_environment::Store;
using lazycode::util::session_environment::Variables;

TEST_CASE("stores replacement snapshots by session", "[session-environment]") {
  Store environments;
  const std::string first = "ses_environment_first";
  const std::string second = "ses_environment_second";

  environments.set(first, Variables{{"TOOLCHAIN", "first"}, {"PATH", "/first/bin"}});
  environments.set(second, Variables{{"TOOLCHAIN", "second"}});
  environments.set(first, Variables{{"TOOLCHAIN", "updated"}});

  REQUIRE(environments.get(first) == Variables{{"TOOLCHAIN", "updated"}});
  REQUIRE(environments.get(second) == Variables{{"TOOLCHAIN", "second"}});

  environments.clear(first);

  REQUIRE_FALSE(environments.get(first).has_value());
  REQUIRE(environments.get(second) == Variables{{"TOOLCHAIN", "second"}});
}

TEST_CASE("stores a copy of the variables map", "[session-environment]") {
  Store environments;
  Variables variables{{"TOOLCHAIN", "first"}};
  environments.set("ses_copy", variables);
  variables["TOOLCHAIN"] = "mutated";
  REQUIRE(environments.get("ses_copy") == Variables{{"TOOLCHAIN", "first"}});
}
