#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace lazycode::ai::claude_agent::usage {

struct Details {
  std::optional<int64_t> thinking_tokens;

  bool operator==(const Details &) const = default;
};

struct Usage {
  std::optional<int64_t> input_tokens;
  std::optional<int64_t> cache_read_input_tokens;
  std::optional<int64_t> cache_creation_input_tokens;
  std::optional<int64_t> output_tokens;
  std::optional<Details> output_tokens_details;

  bool operator==(const Usage &) const = default;
};

struct InputCounts {
  std::optional<int64_t> total;
  std::optional<int64_t> noCache;
  std::optional<int64_t> cacheRead;
  std::optional<int64_t> cacheWrite;

  bool operator==(const InputCounts &) const = default;
};

struct OutputCounts {
  int64_t total = 0;
  int64_t reasoning = 0;
  int64_t text = 0;

  bool operator==(const OutputCounts &) const = default;
};

struct Snapshot {
  InputCounts inputTokens;
  OutputCounts outputTokens;

  bool operator==(const Snapshot &) const = default;
};

class Accumulator {
 public:
  void update(const std::string &id, const Usage &value);
  // Result usage sums the whole turn; only apply it when there was a single
  // model call.
  void result(const Usage &value);
  Snapshot snapshot() const;

 private:
  struct Counts {
    int64_t input = 0;
    int64_t read = 0;
    int64_t write = 0;
    int64_t output = 0;
    int64_t reasoning = 0;
  };

  std::map<std::string, Counts> messages_;
  std::optional<std::string> last_;
};

Accumulator make();

}  // namespace lazycode::ai::claude_agent::usage
