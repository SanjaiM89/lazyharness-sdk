#include "util/pty_ticket.hpp"

#include <cmath>

#include "util/uuid.hpp"

namespace lazycode::util::pty_ticket {

Store::Store(std::chrono::milliseconds ttl, Clock clock)
    : ttl_(ttl),
      clock_(clock ? std::move(clock)
                   : Clock([] { return std::chrono::steady_clock::now(); })) {}

Store::Stored Store::stored(const Scope &scope) const {
  Stored record;
  if (scope.ptyID) {
    record.target = "pty:" + *scope.ptyID;
  } else {
    record.target = "mcp:" + scope.mcpClient.value_or("");
  }
  record.directory = scope.directory;
  record.workspaceID = scope.workspaceID;
  return record;
}

void Store::dropExpired() {
  for (auto it = order_.begin(); it != order_.end();) {
    if (it->expiresAt <= clock_()) {
      index_.erase(it->ticket);
      it = order_.erase(it);
    } else {
      ++it;
    }
  }
}

schema::pty_ticket::ConnectToken Store::issue(const Scope &input) {
  dropExpired();
  const std::string ticket = util::uuid();
  Stored record = stored(input);
  const auto expiresAt = clock_() + ttl_;
  auto existing = index_.find(ticket);
  if (existing != index_.end()) {
    order_.erase(existing->second);
    index_.erase(existing);
  }
  order_.push_front(Entry{ticket, record, expiresAt});
  index_[ticket] = order_.begin();
  while (order_.size() > CAPACITY) {
    index_.erase(order_.back().ticket);
    order_.pop_back();
  }
  const double seconds = std::chrono::duration<double>(ttl_).count();
  const int64_t expiresIn = std::max<int64_t>(1, static_cast<int64_t>(std::llround(seconds)));
  return schema::pty_ticket::ConnectToken{ticket, expiresIn};
}

bool Store::consume(const ConsumeInput &input) {
  dropExpired();
  auto it = index_.find(input.ticket);
  if (it == index_.end()) return false;
  Scope scope{input.ptyID, input.mcpClient, input.directory, input.workspaceID};
  if (!(it->second->record == stored(scope))) return false;
  order_.erase(it->second);
  index_.erase(it);
  return true;
}

}  // namespace lazycode::util::pty_ticket
