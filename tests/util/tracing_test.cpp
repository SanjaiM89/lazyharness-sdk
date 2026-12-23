#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <stdexcept>

#include "util/tracing.hpp"

TEST_CASE("withoutParentSpan drops the parent and restores it", "[tracing]") {
  using lazycode::util::tracing::SpanContext;

  lazycode::util::tracing::setCurrentSpan(SpanContext{.traceId = "t", .spanId = "s", .parentSpanId = "p"});

  const auto inside = lazycode::util::tracing::withoutParentSpan([] { return lazycode::util::tracing::currentSpan(); });
  REQUIRE(inside.has_value());
  REQUIRE(inside->traceId == "t");
  REQUIRE(inside->spanId == "s");
  REQUIRE(inside->parentSpanId.empty());

  // The span is restored for the caller, also when the body throws.
  REQUIRE(lazycode::util::tracing::currentSpan()->parentSpanId == "p");
  REQUIRE_THROWS(lazycode::util::tracing::withoutParentSpan([]() -> int { throw std::runtime_error("boom"); }));
  REQUIRE(lazycode::util::tracing::currentSpan()->parentSpanId == "p");

  lazycode::util::tracing::setCurrentSpan(std::nullopt);
  const auto none = lazycode::util::tracing::withoutParentSpan([] { return lazycode::util::tracing::currentSpan(); });
  REQUIRE_FALSE(none.has_value());
}
