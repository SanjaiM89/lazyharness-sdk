#include "server/pairing.hpp"

#include <openssl/rand.h>

#include <stdexcept>
#include <vector>

namespace lazycode::server::pairing {

namespace {

std::string base64Url(const unsigned char *data, std::size_t size) {
  constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve((size * 4 + 2) / 3);
  std::size_t i = 0;
  while (i + 3 <= size) {
    const unsigned int value = (static_cast<unsigned int>(data[i]) << 16) |
                               (static_cast<unsigned int>(data[i + 1]) << 8) |
                               static_cast<unsigned int>(data[i + 2]);
    out.push_back(kAlphabet[(value >> 18) & 0x3F]);
    out.push_back(kAlphabet[(value >> 12) & 0x3F]);
    out.push_back(kAlphabet[(value >> 6) & 0x3F]);
    out.push_back(kAlphabet[value & 0x3F]);
    i += 3;
  }
  const std::size_t remaining = size - i;
  if (remaining == 1) {
    const unsigned int value = static_cast<unsigned int>(data[i]) << 16;
    out.push_back(kAlphabet[(value >> 18) & 0x3F]);
    out.push_back(kAlphabet[(value >> 12) & 0x3F]);
  } else if (remaining == 2) {
    const unsigned int value = (static_cast<unsigned int>(data[i]) << 16) |
                               (static_cast<unsigned int>(data[i + 1]) << 8);
    out.push_back(kAlphabet[(value >> 18) & 0x3F]);
    out.push_back(kAlphabet[(value >> 12) & 0x3F]);
    out.push_back(kAlphabet[(value >> 6) & 0x3F]);
  }
  return out;
}

}  // namespace

ServerPairing::ServerPairing(Clock::duration ttl, std::size_t capacity)
    : ttl_(ttl), capacity_(capacity) {}

void ServerPairing::prune(Clock::time_point now) {
  for (auto it = codes_.begin(); it != codes_.end();) {
    if (it->second <= now) {
      it = codes_.erase(it);
    } else {
      ++it;
    }
  }
  while (codes_.size() >= capacity_) codes_.erase(codes_.begin());
}

IssuedCode ServerPairing::issue() {
  unsigned char bytes[16];
  if (RAND_bytes(bytes, sizeof(bytes)) != 1)
    throw std::runtime_error("ServerPairing: random bytes unavailable");
  IssuedCode issued;
  issued.code = base64Url(bytes, sizeof(bytes));
  issued.expires_in = std::chrono::duration_cast<std::chrono::seconds>(ttl_).count();
  std::lock_guard<std::mutex> lock(mutex_);
  prune(Clock::now());
  codes_[issued.code] = Clock::now() + ttl_;
  return issued;
}

bool ServerPairing::consume(const std::string &code) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = codes_.find(code);
  if (found == codes_.end()) return false;
  const bool live = found->second > Clock::now();
  codes_.erase(found);
  return live;
}

}  // namespace lazycode::server::pairing
