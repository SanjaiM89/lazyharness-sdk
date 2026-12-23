#pragma once

#include <optional>
#include <string>

#include "ai/route/request.hpp"
#include "ai/schema/messages.hpp"

// Effort markers: a system message whose only part records a reasoning-effort
// change. Protocols with a native per-message update keep them; other routes
// strip them, and a stale final marker is dropped before the request runs.
namespace lazycode::ai::effort_updates {

std::optional<schema::EffortPart> effortUpdate(const schema::Message &message);

// The request without effort markers, unchanged when it had none.
route::Request stripEffortUpdates(const route::Request &request);

// `request` if its protocol lowers effort markers, otherwise stripped.
route::Request applyEffortUpdates(const route::Request &request);

struct ResolvedEffort {
  route::Request request;
  std::optional<std::string> effort;
};

// Reverted or forked history can leave the last marker disagreeing with the
// requested effort: then the markers are stripped. Otherwise the first
// marker's `previous` is the effort to report.
ResolvedEffort resolveEffortUpdates(const route::Request &request,
                                    const std::optional<std::string> &current);

}  // namespace lazycode::ai::effort_updates
