#include "protocol/groups/job.hpp"

namespace lazycode::protocol::groups {

std::vector<Route> jobEndpoints() {
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/job",
      .operationId = "experimental.job.list",
      .summary = "List background jobs",
      .description = "List active and unconsumed background jobs, optionally filtered by owning session, "
                     "descendants, or kind. Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .query = {QueryParameter{"sessionID", "Session.ID", std::nullopt, false,
                               "Filter to background jobs owned by this session."},
                QueryParameter{"kind", "Job.Kind", std::nullopt, false, "Filter by background job kind."},
                QueryParameter{"status", "Job.Status", std::nullopt, false,
                               "Filter by job status (running, completed, error, or cancelled)."},
                QueryParameter{"descendants", "BooleanFromString", std::nullopt, false,
                               "When sessionID is set, also include background jobs owned by child and nested "
                               "subagent sessions."}},
      .success = "{ data: Array<Job.Info> }",
      .errors = {"InvalidRequestError", "SessionNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/job/:id/cancel",
      .operationId = "experimental.job.cancel",
      .summary = "Cancel background job",
      .description = "Cancel a running background job, interrupting the work it started. Cancelling a job that "
                     "already finished does nothing. With quiet=true, no cancellation notice is queued because "
                     "the caller reports it itself. Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .params = {{"id", "string"}},
      .query = {QueryParameter{"quiet", "BooleanFromString", std::nullopt, false,
                               "When true, cancel without queuing a cancellation notice because the caller "
                               "reports it itself."}},
  });
  return out;
}

}  // namespace lazycode::protocol::groups
