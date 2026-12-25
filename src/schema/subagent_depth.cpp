#include "schema/subagent_depth.hpp"

namespace lazycode::schema::subagent_depth {

std::optional<int64_t> reached(const session::Info &parent, const SessionLookup &sessions,
                               const std::vector<config::Entry> &entries) {
  // Config.latest(entries, "experimental") picks the last document that
  // defines `experimental`, even when it omits subagent_depth.
  int64_t limit = 2;
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const auto *document = std::get_if<config::Document>(&*it);
    if (document == nullptr || !document->info.experimental) continue;
    if (document->info.experimental->subagent_depth) limit = *document->info.experimental->subagent_depth;
    break;
  }
  session::Info current = parent;
  for (int64_t depth = 0; depth < limit; ++depth) {
    if (!current.parentID) return std::nullopt;
    const std::optional<session::Info> next = sessions(*current.parentID);
    if (!next) return std::nullopt;
    current = *next;
  }
  return limit;
}

}  // namespace lazycode::schema::subagent_depth
