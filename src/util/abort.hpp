#pragma once

#include <stop_token>

namespace lazycode::util {

// One shared abort reason, like upstream: creating a fresh exception per abort
// retains the aborting stack for as long as the signal is reachable.
struct AbortReason {
  const char *message = "signal is aborted without reason";
  const char *name = "AbortError";
};

const AbortReason &abortReason();

// Mirrors AbortController: an optional cancellation source plus its reason.
class AbortController {
 public:
  void abort();
  [[nodiscard]] bool aborted() const { return source_.stop_requested(); }
  [[nodiscard]] std::stop_token token() const { return source_.get_token(); }
  [[nodiscard]] const AbortReason *reason() const { return reason_; }

 private:
  std::stop_source source_;
  const AbortReason *reason_ = nullptr;
};

void abort(AbortController *controller);

}  // namespace lazycode::util
