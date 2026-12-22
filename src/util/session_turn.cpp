#include "util/session_turn.hpp"

#include <algorithm>
#include <cmath>

#include "util/js_text.hpp"

namespace lazycode::util::session_turn {
namespace {

constexpr double maxDecodeTokensPerSecond = 3000;
constexpr double minReasoningCharactersPerToken = 1;

double stepTokens(const Message &step) {
  return (step.tokens ? step.tokens->output : 0) + (step.tokens ? step.tokens->reasoning : 0);
}

bool hiddenReasoning(const Message &step) {
  const double reasoning = step.tokens ? step.tokens->reasoning : 0;
  if (reasoning <= 0 || !step.content) return false;
  double streamed = 0;
  for (const auto &part : *step.content) {
    if (part.type == "reasoning") streamed += part.text ? static_cast<double>(jsLength(*part.text)) : 0;
  }
  return streamed < reasoning * minReasoningCharactersPerToken;
}

int64_t findIndex(const std::vector<Message> &messages, const std::string &id) {
  for (size_t index = 0; index < messages.size(); index++) {
    if (messages[index].id == id) return static_cast<int64_t>(index);
  }
  return -1;
}

int64_t inputIndex(const std::vector<Message> &messages, int64_t end, bool legacyMode) {
  int64_t input = -1;
  for (int64_t index = end - 1; index >= 0; index--) {
    const Message &message = messages[static_cast<size_t>(index)];
    if (message.type == "idle") return input;
    if (message.type != "user" && message.type != "synthetic") continue;
    if (legacyMode) return index;
    input = index;
  }
  return input;
}

std::vector<Message> turnSteps(const std::vector<Message> &messages, const Message &message, const Options &options) {
  const int64_t index = options.index ? *options.index : findIndex(messages, message.id);
  const int64_t end = index == -1 ? static_cast<int64_t>(messages.size()) : index + 1;
  const int64_t start = inputIndex(messages, end, options.legacy ? *options.legacy : legacy(messages));
  std::vector<Message> steps;
  for (int64_t position = start + 1; position < end; position++) {
    const Message &item = messages[static_cast<size_t>(position)];
    if (item.type == "assistant") steps.push_back(item);
  }
  return steps;
}

}  // namespace

double duration(const std::vector<Message> &messages, const Message &message, const Options &options) {
  if (!message.time.completed) return 0;
  const int64_t index = options.index ? *options.index : findIndex(messages, message.id);
  const int64_t end = index == -1 ? static_cast<int64_t>(messages.size()) : index;
  const int64_t at = inputIndex(messages, end, options.legacy ? *options.legacy : legacy(messages));
  const double created = at >= 0 ? messages[static_cast<size_t>(at)].time.created : message.time.created;
  return std::max(0.0, *message.time.completed - created);
}

std::optional<double> tokensPerSecond(const std::vector<Message> &messages, const Message &message,
                                     const Options &options) {
  const std::vector<Message> steps = turnSteps(messages, message, options);
  std::vector<double> durations;
  for (const auto &step : steps) {
    if (!step.time.streamed) continue;
    const double request = std::max(0.0, *step.time.streamed - step.time.created);
    if (!step.time.firstToken || hiddenReasoning(step)) {
      durations.push_back(request);
      continue;
    }
    const double decode = std::max(0.0, *step.time.streamed - *step.time.firstToken);
    durations.push_back(stepTokens(step) > (decode / 1000) * maxDecodeTokensPerSecond ? request : decode);
  }
  if (steps.empty() || durations.size() != steps.size()) return std::nullopt;
  double output = 0;
  for (const auto &step : steps) output += stepTokens(step);
  double total = 0;
  for (const double value : durations) total += value;
  if (output <= 0 || total <= 0) return std::nullopt;
  // Aggregate before dividing so each step is weighted by its
  // provider-active duration.
  return output / (total / 1000);
}

std::optional<double> cacheHitPercent(const std::optional<CacheTokens> &tokens) {
  if (!tokens || !tokens->cache) return std::nullopt;
  const double read = std::max(0.0, tokens->cache->read);
  const double write = std::max(0.0, tokens->cache->write);
  const double input = std::max(0.0, tokens->input.value_or(0));
  const double prompt = input + read + write;
  if (prompt <= 0) return std::nullopt;
  const double raw = (read / prompt) * 100;
  if (raw >= 99 && raw < 100) return std::floor(raw * 10) / 10;
  return std::floor(raw + 0.5);
}

bool legacy(const std::vector<Message> &messages) {
  return std::none_of(messages.begin(), messages.end(), [](const Message &message) { return message.type == "idle"; });
}

}  // namespace lazycode::util::session_turn
