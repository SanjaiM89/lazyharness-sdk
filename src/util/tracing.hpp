#pragma once

#include <optional>
#include <string>
#include <utility>

namespace lazycode::util::tracing {

// The active span, the C++ analog of Effect's Tracer.ParentSpan fiber
// reference. It lives in thread-local storage; coroutines that resume on
// another thread do not carry it, which matches the single-threaded executor
// this port runs on.
struct SpanContext {
  std::string traceId;
  std::string spanId;
  std::string parentSpanId;

  bool operator==(const SpanContext &) const = default;
};

std::optional<SpanContext> currentSpan();
void setCurrentSpan(std::optional<SpanContext> span);

namespace detail {

// Restores the previous span when the scope ends, including on exceptions.
class SpanScope {
 public:
  explicit SpanScope(std::optional<SpanContext> span);
  ~SpanScope();
  SpanScope(const SpanScope &) = delete;
  SpanScope &operator=(const SpanScope &) = delete;

 private:
  std::optional<SpanContext> saved_;
};

}  // namespace detail

// Runs `body` with no parent span in scope, so nested work starts a fresh
// trace instead of attaching to the caller's span.
template <class Body>
auto withoutParentSpan(Body &&body) {
  std::optional<SpanContext> span = currentSpan();
  if (span) span->parentSpanId.clear();
  const detail::SpanScope scope(std::move(span));
  return std::forward<Body>(body)();
}

}  // namespace lazycode::util::tracing
