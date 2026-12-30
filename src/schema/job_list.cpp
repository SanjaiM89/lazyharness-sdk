#include "schema/job_list.hpp"

#include <algorithm>
#include <set>
#include <type_traits>

namespace lazycode::schema::job_list {

void Active::set(std::string key, Live live) {
  for (auto &entry : entries_) {
    if (entry.first == key) {
      entry.second = std::move(live);
      return;
    }
  }
  entries_.emplace_back(std::move(key), std::move(live));
}

const Live *Active::get(const std::string &key) const {
  for (const auto &entry : entries_) {
    if (entry.first == key) return &entry.second;
  }
  return nullptr;
}

namespace {

struct ItemInput {
  std::string id;
  job::Status status = job::Status::running;
  std::optional<std::string> title;
  double started = 0;
  std::optional<double> completed;
  std::optional<job::Progress> progress;
  job_recovery::Recovery recovery;
};

Item toItem(const ItemInput &input) {
  const auto base = [&] {
    job::Base out;
    out.id = input.id;
    out.status = input.status;
    out.title = input.title;
    out.time.started = input.started;
    out.time.completed = input.completed;
    out.progress = input.progress;
    return out;
  };
  return std::visit(
      [&](const auto &recovery) -> Item {
        using T = std::decay_t<decltype(recovery)>;
        if constexpr (std::is_same_v<T, job_recovery::CodeMode>) {
          job::CodeMode out;
          out.base = base();
          out.base.sessionID = recovery.sessionID;
          return out;
        } else if constexpr (std::is_same_v<T, job_recovery::Shell>) {
          job::Shell out;
          out.base = base();
          out.base.sessionID = recovery.sessionID;
          out.shellID = recovery.shellID;
          out.command = recovery.command;
          out.persistent = shell_persistent::present(shell_persistent::Marker{recovery.persistent}).persistent;
          return out;
        } else if constexpr (std::is_same_v<T, job_recovery::SubagentRecovery>) {
          job::Subagent out;
          out.base = base();
          out.base.sessionID = recovery.parentSessionID;
          out.childSessionID = recovery.childSessionID;
          out.agent = recovery.agent;
          out.description = recovery.description;
          return out;
        } else if constexpr (std::is_same_v<T, job_recovery::VideoRecovery>) {
          job::Video out;
          out.base = base();
          out.base.sessionID = recovery.sessionID;
          out.path = recovery.path;
          return out;
        } else {
          job::Image out;
          out.base = base();
          out.base.sessionID = recovery.sessionID;
          out.path = recovery.path;
          out.model = recovery.model;
          return out;
        }
      },
      input.recovery);
}

ItemInput fromLive(const Live &live, const job_recovery::Recovery &recovery) {
  ItemInput input;
  input.id = live.info.id;
  input.status = live.info.status;
  input.title = live.info.title;
  input.started = live.info.started_at;
  input.completed = live.info.completed_at;
  input.progress = live.info.progress;
  input.recovery = recovery;
  return input;
}

}  // namespace

Item item(const Info &info, const job_recovery::Recovery &recovery) {
  ItemInput input;
  input.id = info.id;
  input.status = info.status;
  input.title = info.title;
  input.started = info.started_at;
  input.completed = info.completed_at;
  input.progress = info.progress;
  input.recovery = recovery;
  return toItem(input);
}

std::vector<Item> read(const std::vector<Row> &rows, const Active &active) {
  std::vector<Row> ordered = rows;
  std::stable_sort(ordered.begin(), ordered.end(), [](const Row &left, const Row &right) {
    if (left.time_created != right.time_created) return left.time_created < right.time_created;
    return left.notification_id < right.notification_id;
  });

  std::set<std::string> seen;
  std::vector<Item> items;
  for (const Row &row : ordered) {
    const auto decoded = decode<job_recovery::Recovery>(row.recovery);
    if (!decoded.hasValue()) continue;
    seen.insert(row.notification_id);
    const Live *live = active.get(row.id);
    const bool sameGeneration = live != nullptr && live->info.notificationID.has_value() &&
                                *live->info.notificationID == row.notification_id;
    const job::Status status = sameGeneration ? live->info.status : row.status;
    const std::optional<double> completed =
        sameGeneration ? live->info.completed_at
                       : (row.status != job::Status::running ? std::optional<double>(row.time_updated) : std::nullopt);
    std::optional<std::string> title = row.title;
    if (sameGeneration && live->info.title) title = live->info.title;

    ItemInput input;
    input.id = row.id;
    input.status = status;
    input.title = std::move(title);
    input.started = row.time_created;
    input.completed = completed;
    if (sameGeneration) input.progress = live->info.progress;
    input.recovery = decoded.value();
    items.push_back(toItem(input));
  }

  for (const auto &entry : active.entries()) {
    const Live &live = entry.second;
    if (live.consumed || live.settling) continue;
    if (!live.isBackgrounded || !live.recovery) continue;
    if (live.info.notificationID && seen.contains(*live.info.notificationID)) continue;
    items.push_back(toItem(fromLive(live, *live.recovery)));
  }
  return items;
}

}  // namespace lazycode::schema::job_list
