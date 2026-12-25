#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "ai/schema/errors.hpp"
#include "util/result.hpp"

namespace lazycode::ai::model_retry {

using Error = ::lazycode::ai::schema::AIError;
using Reason = ::lazycode::ai::schema::AIErrorReason;

inline constexpr int64_t RETRY_AFTER_MAX = 15 * 60 * 1000;
inline constexpr int64_t UNREACHABLE_WINDOW = 60 * 60 * 1000;
inline constexpr int64_t UNREACHABLE_GAP_MAX = 30 * 1000;

struct Decision {
  int attempt = 0;
  int64_t delay = 0;
  bool retry = true;

  bool operator==(const Decision &) const = default;
};

// Whether the failure says this machine has no network path to the

// provider's host.
bool isUnreachable(const Error &error);
bool isUnreachable(const Reason &reason);

// Whether the failure is certificate validation that another attempt cannot fix.
bool isCertificateFailure(const Reason &reason);

// Retry policy state: the general allowance, the unreachable-host budget, and
// the consecutive timeout count. Created for one logical call.
class Policy {
 public:
  using Now = std::function<int64_t()>;

  explicit Policy(Now now = defaultNow());

  // `retry` is the caller's retryability decision for the cause. Returns no
  // decision once the applicable allowance is exhausted.
  std::optional<Decision> decide(const Error &cause, bool retry);

  int64_t nowMillis() const { return now_(); }

  static Now defaultNow();

 private:
  std::optional<int64_t> generalDelay(const Error &cause);
  std::optional<int64_t> unreachableDelay();

  Now now_;
  int attempt_ = 1;
  int timeouts_ = 0;
  int generalIndex_ = 0;
  bool unreachableStarted_ = false;
  int64_t unreachableStart_ = 0;
  int unreachableIndex_ = 0;
};

// Retry a buffered model call from scratch; failed attempts never contribute
// to its returned output.
template <typename T, typename Call, typename Sleep>
Result<T, Error> retry(Policy &policy, Call &&call, Sleep &&sleep) {
  while (true) {
    Result<T, Error> result = call();
    if (result.hasValue()) return result;
    const Error &failure = result.error();
    auto decision = policy.decide(failure, failure.isRetryable());
    if (!decision || !decision->retry) return result;
    sleep(decision->delay);
  }
}

// One-shot generations can be billed per attempt, so they retry only failures
// the provider never ran, a few times.
bool notRun(const Error &error);

template <typename T, typename Call, typename Sleep>
Result<T, Error> retryOneShot(Policy &policy, Call &&call, Sleep &&sleep) {
  constexpr int ONE_SHOT_RETRIES = 3;
  int retries = 0;
  while (true) {
    Result<T, Error> result = call();
    if (result.hasValue()) return result;
    const Error &failure = result.error();
    auto decision = policy.decide(failure, notRun(failure));
    if (!decision || !decision->retry || retries++ >= ONE_SHOT_RETRIES) return result;
    sleep(decision->delay);
  }
}

}  // namespace lazycode::ai::model_retry
