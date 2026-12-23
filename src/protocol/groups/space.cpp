#include "protocol/groups/space.hpp"

namespace lazycode::protocol::groups {

namespace {

constexpr std::string_view FOLLOW =
    " To follow a space, a client opens /api/event and reads its stream ID from server.connected, syncs with "
    "experimental.space.sync until no space has a `next` or is left without a page, then subscribes the stream "
    "with the saved cursor through experimental.space.subscribe and applies the stream's events in order. On "
    "experimental.space.resync it syncs and subscribes that space again; after a reconnect it subscribes again "
    "with its latest cursor.";

constexpr std::string_view EXPERIMENTAL = "Experimental: may change without compatibility guarantees.";

std::string described(const std::string &description) {
  return description + std::string(FOLLOW) + " " + std::string(EXPERIMENTAL);
}

}  // namespace

std::vector<Route> spaceEndpoints() {
  std::vector<Route> out;
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/space/write",
      .operationId = "experimental.space.write",
      .summary = "Write values",
      .description = described(
          "Commit 1 to 1024 changes, across any spaces, in one transaction, their values at most 1 MiB of UTF-8 "
          "in total. A string value sets the space's key, replacing any previous value; null deletes it, and "
          "deleting an unset key changes nothing. In request order, each change that changes a key takes its "
          "space's next revision and goes to that space's subscribers as its own experimental.space.updated or "
          "experimental.space.deleted event, so a key that appears twice keeps its last value. Values are "
          "client-defined, such as JSON text, and sent back unchanged. Returns each space's revision after the "
          "write, in the order the spaces first appear."),
      .tags = {"experimental"},
      .requestBody = "{ changes: Array<Space.Change> }",
      .success = "{ spaces: Array<{ space: Space.Name, revision: Space.Revision, cursor: Space.Cursor }> }",
      .errors = {"InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/space/sync",
      .operationId = "experimental.space.sync",
      .summary = "Sync spaces",
      .description = described(
          "Read one page for each of 1 to 100 distinct spaces, in request order, with at most 500 keys across "
          "all pages: a snapshot page, or a delta of the keys changed and deleted since the cursor. A delta "
          "whose deletions were purged comes back as a snapshot. Apply a delta page at once; apply a snapshot "
          "page's entries at once, and remove the keys none of the snapshot's pages held after its last one, "
          "the page without `next` or the one before a delta. Once the 500 keys are used up, the remaining "
          "spaces get no page: sync them again with the same cursor, together with the `next` of the pages "
          "that have one."),
      .tags = {"experimental"},
      .requestBody = "{ spaces: Array<{ space: Space.Name, cursor?: Space.Cursor }> }",
      .success = "{ pages: Array<Space.Page> }",
      .errors = {"InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/space/subscribe",
      .operationId = "experimental.space.subscribe",
      .summary = "Subscribe stream",
      .description = described(
          "Send 1 to 100 distinct spaces' changes to an open event stream, replacing any earlier subscription "
          "of those spaces on it: first the changes since each cursor as experimental.space.updated and "
          "experimental.space.deleted events in revision order, then every later change the same way, none "
          "missed or repeated. The catch-ups read at most 500 changes together, in request order: a space whose "
          "changes do not fit what is left, every space after they are used up, and one whose cursor is "
          "unusable get experimental.space.resync instead."),
      .tags = {"experimental"},
      .requestBody = "{ stream: string, spaces: Array<{ space: Space.Name, cursor: Space.Cursor }> }",
      .errors = {"InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/space/unsubscribe",
      .operationId = "experimental.space.unsubscribe",
      .summary = "Unsubscribe stream",
      .description = described(
          "Stop sending these 1 to 100 distinct spaces' changes to an open event stream, including a catch-up "
          "still going out. Spaces it does not follow are ignored."),
      .tags = {"experimental"},
      .requestBody = "{ stream: string, spaces: Array<Space.Name> }",
      .errors = {"InvalidRequestError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/space/reset",
      .operationId = "experimental.space.reset",
      .summary = "Reset revisions",
      .description = described(
          "Replace the epoch, so every client's saved cursor becomes unusable and its next sync starts from a "
          "snapshot. A restored backup brings back its old epoch, and cursors issued after the backup would "
          "then get wrong deltas: after restoring one, call this before clients reconnect, and do not serve "
          "writes or subscribers until it has run."),
      .tags = {"experimental"},
  });
  return out;
}

}  // namespace lazycode::protocol::groups
