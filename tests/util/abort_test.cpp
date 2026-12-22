#include <catch2/catch_test_macros.hpp>

#include <string>

#include "util/abort.hpp"

TEST_CASE("aborts with an AbortError that does not record the caller's stack", "[abort]") {
  lazycode::util::AbortController controller;
  const auto disposeComponent = [&controller] { lazycode::util::abort(&controller); };
  disposeComponent();
  REQUIRE(controller.aborted());
  // The reason is the module's shared value, not one created at the call site.
  REQUIRE(controller.reason() == &lazycode::util::abortReason());
  REQUIRE(std::string(controller.reason()->name) == "AbortError");
}
