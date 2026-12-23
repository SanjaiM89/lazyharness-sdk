#include "util/tracing.hpp"

#include <optional>
#include <utility>

namespace lazycode::util::tracing {
namespace {

std::optional<SpanContext> &current() {
  static thread_local std::optional<SpanContext> span;
  return span;
}

}  // namespace

std::optional<SpanContext> currentSpan() { return current(); }

void setCurrentSpan(std::optional<SpanContext> span) { current() = std::move(span); }

detail::SpanScope::SpanScope(std::optional<SpanContext> span) : saved_(currentSpan()) {
  setCurrentSpan(std::move(span));
}

detail::SpanScope::~SpanScope() { setCurrentSpan(std::move(saved_)); }

}  // namespace lazycode::util::tracing
