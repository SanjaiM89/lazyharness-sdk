#include "util/retry.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace lazycode::util {
namespace {

constexpr std::array<std::string_view, 9> transientMessages = {
    "load failed",          "network connection was lost", "network request failed", "failed to fetch", "econnreset",
    "econnrefused",         "epipe",                       "etimedout",              "socket hang up",
};

std::string lowered(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return out;
}

bool isTransientAt(const RetryError &error, int depth) {
  const std::string message = lowered(error.message + " " + error.code);
  for (const std::string_view marker : transientMessages) {
    if (message.find(marker) != std::string::npos) return true;
  }
  if (!error.cause || depth >= 5) return false;
  return isTransientAt(*error.cause, depth + 1);
}

}  // namespace

bool isTransientError(const RetryError &error) { return isTransientAt(error, 0); }

}  // namespace lazycode::util
