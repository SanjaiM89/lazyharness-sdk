#include "ai/claude_agent/usage.hpp"

#include <algorithm>

namespace lazycode::ai::claude_agent::usage {

void Accumulator::update(const std::string &id, const Usage &value) {
  auto found = messages_.find(id);
  if (found == messages_.end()) {
    found = messages_.emplace(id, Counts{}).first;
    last_ = id;
  }
  auto &counts = found->second;
  counts.input = std::max(counts.input, value.input_tokens.value_or(0));
  counts.read = std::max(counts.read, value.cache_read_input_tokens.value_or(0));
  counts.write = std::max(counts.write, value.cache_creation_input_tokens.value_or(0));
  counts.output = std::max(counts.output, value.output_tokens.value_or(0));
  const int64_t reasoning = value.output_tokens_details ? value.output_tokens_details->thinking_tokens.value_or(0) : 0;
  counts.reasoning = std::max(counts.reasoning, reasoning);
}

void Accumulator::result(const Usage &value) {
  if (messages_.size() <= 1) update(last_.value_or("result"), value);
}

Snapshot Accumulator::snapshot() const {
  int64_t output = 0;
  int64_t reasoning = 0;
  for (const auto &[_, counts] : messages_) {
    output += counts.output;
    reasoning += counts.reasoning;
  }
  Snapshot result;
  result.outputTokens = OutputCounts{output, reasoning, output - reasoning};
  if (last_) {
    const auto found = messages_.find(*last_);
    if (found != messages_.end()) {
      const auto &counts = found->second;
      result.inputTokens.total = counts.input + counts.read + counts.write;
      result.inputTokens.noCache = counts.input;
      result.inputTokens.cacheRead = counts.read;
      result.inputTokens.cacheWrite = counts.write;
    }
  }
  return result;
}

Accumulator make() { return Accumulator{}; }

}  // namespace lazycode::ai::claude_agent::usage
