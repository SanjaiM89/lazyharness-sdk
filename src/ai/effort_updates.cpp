#include "ai/effort_updates.hpp"

#include <utility>
#include <vector>

#include "ai/api_internal.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::effort_updates {

std::optional<schema::EffortPart> effortUpdate(const schema::Message &message) {
  const auto *system = std::get_if<schema::SystemMessage>(&message);
  if (system == nullptr || system->content.size() != 1) return std::nullopt;
  if (const auto *part = std::get_if<schema::EffortPart>(&system->content[0])) return *part;
  return std::nullopt;
}

route::Request stripEffortUpdates(const route::Request &request) {
  std::vector<schema::Message> messages;
  messages.reserve(request.messages.size());
  for (const auto &message : request.messages)
    if (!effortUpdate(message)) messages.push_back(message);
  if (messages.size() == request.messages.size()) return request;
  route::Request out = request;
  out.messages = std::move(messages);
  return out;
}

route::Request applyEffortUpdates(const route::Request &request) {
  const auto wire = api_internal::httpApi(request.model);
  if (wire && wire->protocol.supportsEffortUpdates && wire->protocol.supportsEffortUpdates(request))
    return request;
  return stripEffortUpdates(request);
}

ResolvedEffort resolveEffortUpdates(const route::Request &request,
                                    const std::optional<std::string> &current) {
  std::vector<schema::EffortPart> updates;
  for (const auto &message : request.messages)
    if (const auto update = effortUpdate(message)) updates.push_back(*update);
  if (updates.empty()) return ResolvedEffort{.request = request, .effort = current};
  if (updates.back().effort != current)
    return ResolvedEffort{.request = stripEffortUpdates(request), .effort = current};
  return ResolvedEffort{.request = request, .effort = updates.front().previous};
}

}  // namespace lazycode::ai::effort_updates
