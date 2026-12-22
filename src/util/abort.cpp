#include "util/abort.hpp"

namespace lazycode::util {

const AbortReason &abortReason() {
  static const AbortReason reason;
  return reason;
}

void AbortController::abort() {
  reason_ = &abortReason();
  source_.request_stop();
}

void abort(AbortController *controller) {
  if (controller) controller->abort();
}

}  // namespace lazycode::util
