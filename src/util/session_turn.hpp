#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lazycode::util::session_turn {

struct TokenCache {
  double read = 0;
  double write = 0;
};

struct Tokens {
  std::optional<double> input;
  double output = 0;
  double reasoning = 0;
  std::optional<TokenCache> cache;
};

struct Time {
  double created = 0;
  std::optional<double> firstToken;
  std::optional<double> streamed;
  std::optional<double> completed;
};

struct Content {
  std::string type;
  std::optional<std::string> text;
};

// The fields of a session message that turn measurements read.
struct Message {
  std::string id;
  std::string type;
  Time time;
  std::optional<Tokens> tokens;
  std::optional<std::vector<Content>> content;
};

struct Options {
  std::optional<int64_t> index;
  std::optional<bool> legacy;
};

// Milliseconds from the prompt that started the turn until message completed,
// or 0 while it runs.
double duration(const std::vector<Message> &messages, const Message &message, const Options &options = {});

// Output and reasoning tokens per second while the provider streamed them, or
// nothing until every step has streamed.
std::optional<double> tokensPerSecond(const std::vector<Message> &messages, const Message &message,
                                     const Options &options = {});

struct CacheTokens {
  std::optional<double> input;
  std::optional<TokenCache> cache;
};

// Prompt cache hit percentage, or nothing when the step has no prompt tokens.
std::optional<double> cacheHitPercent(const std::optional<CacheTokens> &tokens);

bool legacy(const std::vector<Message> &messages);

}  // namespace lazycode::util::session_turn
