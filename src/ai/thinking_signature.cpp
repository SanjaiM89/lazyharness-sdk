#include "ai/thinking_signature.hpp"

#include <variant>

namespace lazycode::ai::thinking_signature {
namespace {

std::string routeKey(const Resolved &resolved) {
  std::string base;
  if (resolved.model.api.baseURL) {
    if (const auto *fixed = std::get_if<std::string>(&*resolved.model.api.baseURL)) base = *fixed;
  }
  return resolved.ref.providerID + "/" + resolved.ref.id + "/" + base;
}

}  // namespace

Resolved Service::apply(const Resolved &resolved) const {
  if ((resolved.model.compatibility && resolved.model.compatibility->requireSignature.has_value()) ||
      !rejected_.contains(routeKey(resolved))) {
    return resolved;
  }
  Resolved out = resolved;
  if (!out.model.compatibility) out.model.compatibility.emplace();
  out.model.compatibility->requireSignature = true;
  return out;
}

void Service::reject(const Resolved &resolved) { rejected_.insert(routeKey(resolved)); }

}  // namespace lazycode::ai::thinking_signature
