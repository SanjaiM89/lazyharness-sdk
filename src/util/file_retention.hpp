#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::util::file_retention {

// Injectable filesystem operations matching the parts of FSUtil that cleanup
// uses. Stat failures are absent mtimes; remove failures are ignored.
struct Fs {
  // Modification time in epoch milliseconds, or nullopt when stat failed or
  // the entry has no modification time.
  std::function<std::optional<int64_t>(const std::string &)> mtimeMillis;
  std::function<void(const std::string &)> remove;
};

// Removes files whose modification time is older than `retentionMillis`
// before `nowMillis`. Files without a usable mtime and removal failures are
// left alone; the remaining files are still processed.
void cleanup(const Fs &fs, const std::vector<std::string> &files, double retentionMillis, int64_t nowMillis);

}  // namespace lazycode::util::file_retention
