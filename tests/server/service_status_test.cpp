#include <catch2/catch_test_macros.hpp>

#include "server/service_status.hpp"

namespace {

using lazycode::server::service_status::ServiceStatus;
using lazycode::server::service_status::StateType;

}  // namespace

TEST_CASE("moves from starting to ready", "[server][service-status]") {
  ServiceStatus status;
  REQUIRE(status.current() == StateType::starting);
  status.ready();
  REQUIRE(status.current() == StateType::ready);
}

TEST_CASE("keeps a startup failure until shutdown", "[server][service-status]") {
  ServiceStatus status;
  status.fail();
  status.ready();
  status.fail();
  REQUIRE(status.current() == StateType::failed);
}

TEST_CASE("keeps stopping after shutdown begins", "[server][service-status]") {
  ServiceStatus status;
  status.beginStopping();
  REQUIRE(status.current() == StateType::stopping);
  status.beginStopping();
  REQUIRE(status.current() == StateType::stopping);
}
