#include "client/service_version.hpp"

namespace lazycode::client::service {

bool matchesVersion(const std::optional<std::string> &version, const DiscoverOptions &options) {
  if (!options.version) return true;
  if (!version) return false;
  if (options.version->predicate) return options.version->predicate(*version);
  return options.version->exact && *options.version->exact == *version;
}

}  // namespace lazycode::client::service
