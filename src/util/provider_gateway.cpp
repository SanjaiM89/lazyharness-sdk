#include "util/provider_gateway.hpp"

#include "util/hash.hpp"

namespace lazycode::util::provider_gateway {

std::string fingerprint(std::optional<std::string_view> secret) {
  if (!secret || secret->empty()) return "";
  return lazycode::util::hash::sha256(*secret).substr(0, 16);
}

}  // namespace lazycode::util::provider_gateway
