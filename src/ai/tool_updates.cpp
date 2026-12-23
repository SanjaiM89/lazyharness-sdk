#include "ai/tool_updates.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "ai/api_internal.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai {

std::vector<ToolUpdate> toolUpdateKinds(const route::Request &request) {
  const auto wire = api_internal::httpApi(request.model);
  const auto encoding = wire ? wire->protocol.toolUpdates : std::nullopt;
  if (!encoding) return {};
  const auto capabilities = request.model.language ? request.model.language->capabilities : std::nullopt;
  if (!capabilities || !capabilities->tools || !capabilities->tools->updates) return {};
  std::vector<ToolUpdate> out;
  for (const auto &kind : *capabilities->tools->updates) {
    if (std::find(encoding->kinds.begin(), encoding->kinds.end(), kind) != encoding->kinds.end())
      out.push_back(kind);
  }
  return out;
}

route::Request planToolUpdates(const route::Request &request) {
  const auto wire = api_internal::httpApi(request.model);
  const std::optional<ToolUpdateEncoding> encoding = wire ? wire->protocol.toolUpdates : std::nullopt;
  return planToolUpdates(request, toolUpdateKinds(request), encoding);
}

}  // namespace lazycode::ai
