#pragma once

#include <cstdint>
#include <string>

namespace lazycode::util::heap_snapshot {

struct Memory {
  int64_t rss = 0;
  int64_t heapTotal = 0;
  int64_t heapUsed = 0;
  int64_t external = 0;
  int64_t arrayBuffers = 0;

  bool operator==(const Memory &) const = default;
};

struct Result {
  std::string path;
  int64_t pid = 0;
  Memory memory;

  bool operator==(const Result &) const = default;
};

// Writes a heap snapshot of this process into `directory` (created
// recursively) and returns once the file is complete, with the memory just
// before the snapshot was taken. Concurrent calls serialize on one
// process-wide permit. Throws std::system_error on IO failure.
Result write(const std::string &directory);

}  // namespace lazycode::util::heap_snapshot
