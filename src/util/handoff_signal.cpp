#include "util/handoff_signal.hpp"

#include <chrono>

namespace lazycode::util::server_handoff {
namespace {

std::int64_t currentTimeMillis() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

}  // namespace

Handoff::Handoff(Options options)
    : ttlMs_(options.ttlMs),
      now_(options.now ? std::move(options.now) : std::function<std::int64_t()>(currentTimeMillis)) {}

void Handoff::begin() { expiresAt_ = now_() + ttlMs_; }

void Handoff::clear() { expiresAt_ = 0; }

bool Handoff::active() const { return now_() < expiresAt_; }

Handoff make(Options options) { return Handoff(std::move(options)); }

}  // namespace lazycode::util::server_handoff
