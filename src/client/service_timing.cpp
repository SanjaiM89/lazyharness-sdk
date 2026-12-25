#include "client/service_timing.hpp"

namespace lazycode::client::service {
namespace {

std::map<const void *, EnsureTiming> &timings() {
  static std::map<const void *, EnsureTiming> table;
  return table;
}

}  // namespace

EnsureTiming ensureTiming(const void *options) {
  const auto &table = timings();
  const auto found = table.find(options);
  return found == table.end() ? defaultEnsureTiming : found->second;
}

void withEnsureTiming(const void *options, const EnsureTiming &overrides) {
  timings()[options] = overrides;
}

}  // namespace lazycode::client::service
