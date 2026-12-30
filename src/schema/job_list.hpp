#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/job.hpp"
#include "schema/job_recovery.hpp"

namespace lazycode::schema::job_list {

// The listed public shape of one background job.
using Item = job::Info;

// The runtime Job.Info fields the listing helper reads.
struct Info {
  std::string id;
  std::string type;
  std::optional<std::string> title;
  job::Status status = job::Status::running;
  double started_at = 0;
  std::optional<double> completed_at;
  std::optional<std::string> output;
  std::optional<std::string> error;
  std::optional<job::Progress> progress;
  std::optional<Json> metadata;
  std::optional<std::string> notificationID;
  bool quiet = false;
};

struct Live {
  Info info;
  bool isBackgrounded = false;
  bool consumed = false;
  bool settling = false;
  std::optional<job_recovery::Recovery> recovery;
};

// One job table row as Drizzle exposes it, with the JSON recovery column
// already parsed.
struct Row {
  std::string notification_id;
  std::string id;
  std::string session_id;
  std::optional<std::string> child_session_id;
  std::string kind;
  std::optional<std::string> title;
  job::Status status = job::Status::running;
  std::optional<std::string> output;
  std::optional<std::string> error;
  Json recovery;
  double time_created = 0;
  double time_updated = 0;
};

// Active jobs keyed by id, preserving JavaScript Map insertion order: setting
// an existing key replaces its value without moving the entry.
class Active {
 public:
  void set(std::string key, Live live);
  [[nodiscard]] const Live *get(const std::string &key) const;
  [[nodiscard]] const std::vector<std::pair<std::string, Live>> &entries() const { return entries_; }

 private:
  std::vector<std::pair<std::string, Live>> entries_;
};

// The listed shape of one live job.
Item item(const Info &info, const job_recovery::Recovery &recovery);

// Folds ordered job table rows and active jobs into background job listings:
// invalid recovery rows are skipped, matching live generations override stored
// status/title/completion/progress, and eligible live-only jobs follow in
// insertion order.
std::vector<Item> read(const std::vector<Row> &rows, const Active &active);

}  // namespace lazycode::schema::job_list
