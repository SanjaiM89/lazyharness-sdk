#include "util/file_retention.hpp"

namespace lazycode::util::file_retention {

void cleanup(const Fs &fs, const std::vector<std::string> &files, double retentionMillis, int64_t nowMillis) {
  const double cutoff = static_cast<double>(nowMillis) - retentionMillis;
  for (const std::string &file : files) {
    std::optional<int64_t> mtime;
    try {
      if (fs.mtimeMillis) mtime = fs.mtimeMillis(file);
    } catch (...) {
      mtime.reset();
    }
    if (!mtime || static_cast<double>(*mtime) >= cutoff) continue;
    try {
      if (fs.remove) fs.remove(file);
    } catch (...) {
      // Removal failures are ignored, like Effect.ignore upstream.
    }
  }
}

}  // namespace lazycode::util::file_retention
