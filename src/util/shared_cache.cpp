#include "util/shared_cache.hpp"

#include <string>

#include "util/hash.hpp"

namespace lazycode::util::shared_cache {

std::string fingerprint(std::string_view secret) { return hash::sha256(secret).substr(0, 16); }

bool transientStatus(int status) {
  switch (status) {
    case 408:
    case 429:
    case 500:
    case 502:
    case 503:
    case 504:
      return true;
    default:
      return false;
  }
}

bool transient(const ErrorInfo &error) {
  switch (error.kind) {
    case ErrorKind::timeout:
    case ErrorKind::transport:
      return true;
    case ErrorKind::status:
      return transientStatus(error.status);
    case ErrorKind::other:
      return false;
  }
  return false;
}

}  // namespace lazycode::util::shared_cache
