#include "client/service.hpp"

#include <utility>

namespace lazycode::client::service {

VersionRequirement VersionRequirement::exactVersion(std::string value) {
  VersionRequirement requirement;
  requirement.exact = std::move(value);
  return requirement;
}

VersionRequirement VersionRequirement::matches(std::function<bool(const std::string &)> fn) {
  VersionRequirement requirement;
  requirement.predicate = std::move(fn);
  return requirement;
}

}  // namespace lazycode::client::service
