#include "util/effect_flock.hpp"

#include <string>

namespace lazycode::util::effect_flock {
namespace {

bool isCompromise(const std::string &message) {
  return message.find("compromise") != std::string::npos ||
         message.find("token mismatch") != std::string::npos;
}

}  // namespace

void Lock::release() {
  try {
    lease_.release();
  } catch (const std::runtime_error &error) {
    const std::string message = error.what();
    if (isCompromise(message)) throw LockCompromisedError(message);
    throw;
  }
}

Lock acquire(const std::string &key, const std::optional<std::string> &dir, const Options &options) {
  flock::Options flockOptions;
  flockOptions.dir = dir;
  flockOptions.signal = options.signal;
  flockOptions.staleMs = options.staleMs;
  flockOptions.timeoutMs = options.timeoutMs;
  try {
    return Lock(flock::acquire(key, flockOptions));
  } catch (const std::runtime_error &error) {
    const std::string message = error.what();
    if (message.find("Timed out waiting for lock") != std::string::npos) throw LockTimeoutError(key);
    if (isCompromise(message)) throw LockCompromisedError(message);
    throw;
  }
}

}  // namespace lazycode::util::effect_flock
