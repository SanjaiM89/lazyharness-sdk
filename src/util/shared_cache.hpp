#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lazycode::util::shared_cache {

// How long a result stays fresh, and how often callers refresh, unless a
// caller passes its own.
inline constexpr int64_t intervalMillis = 10 * 60 * 1000;

// A short, one-way stand-in for a secret in a cache key, so a secret changed
// in place loads again.
std::string fingerprint(std::string_view secret);

enum class ErrorKind { other, timeout, transport, status };

struct ErrorInfo {
  ErrorKind kind = ErrorKind::other;
  int status = 0;

  bool operator==(const ErrorInfo &) const = default;
};

// Whether an HTTP status code counts as transient for shared cache retries.
bool transientStatus(int status);

// Network errors, timeouts and HTTP 408, 429, 500, 502, 503 or 504, as
// Effect's `HttpClient.retryTransient` counts them.
bool transient(const ErrorInfo &error);

}  // namespace lazycode::util::shared_cache
