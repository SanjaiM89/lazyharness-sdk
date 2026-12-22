#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "util/session_turn.hpp"

using namespace lazycode::util::session_turn;

namespace {

Message input(const std::string &id, double created) {
  return Message{.id = id, .type = "user", .time = Time{.created = created}};
}

Message step(const std::string &id, Time time, std::optional<double> output = std::nullopt, double reasoning = 0) {
  Message message{.id = id, .type = "assistant", .time = time};
  if (output) message.tokens = Tokens{.output = *output, .reasoning = reasoning};
  return message;
}

Message systemMessage(const std::string &id, double created) {
  return Message{.id = id, .type = "system", .time = Time{.created = created}};
}

}  // namespace

TEST_CASE("measures turn duration from the user prompt across assistant steps", "[session-turn]") {
  const Message final = step("assistant-2", Time{.created = 27000, .completed = 30000});
  const std::vector<Message> messages = {input("user-1", 1000),
                                        step("assistant-1", Time{.created = 8000, .completed = 11000}), final};
  REQUIRE(duration(messages, final) == 29000);
}

TEST_CASE("measures decode throughput from the first streamed token", "[session-turn]") {
  const Message first =
      step("assistant-1", Time{.created = 6000, .firstToken = 8000, .streamed = 10000, .completed = 20000}, 20, 5);
  const Message final =
      step("assistant-2", Time{.created = 24000, .firstToken = 25000, .streamed = 28000, .completed = 31000}, 30, 10);
  const std::vector<Message> messages = {input("user-1", 1000), first, final};
  REQUIRE(tokensPerSecond(messages, final) == std::optional<double>(13));
}

TEST_CASE("falls back to the request window for steps recorded without a first token", "[session-turn]") {
  const Message first =
      step("assistant-1", Time{.created = 6000, .streamed = 10000, .completed = 20000}, 20, 5);
  const Message final =
      step("assistant-2", Time{.created = 24000, .firstToken = 25000, .streamed = 28000, .completed = 31000}, 30, 10);
  const std::vector<Message> messages = {input("user-1", 1000), first, final};
  REQUIRE(tokensPerSecond(messages, final) == std::optional<double>(65.0 / 7.0));
}

TEST_CASE("falls back to the request window when tokens arrive in a burst after the first token", "[session-turn]") {
  const Message first =
      step("assistant-1", Time{.created = 0, .firstToken = 3600, .streamed = 3613, .completed = 4000}, 36, 200);
  const Message final =
      step("assistant-2", Time{.created = 5000, .firstToken = 6000, .streamed = 9000, .completed = 9500}, 300, 0);
  const std::vector<Message> messages = {input("user-1", 0), first, final};
  REQUIRE(tokensPerSecond(messages, final) == std::optional<double>(536.0 / 6.613));
}

TEST_CASE("falls back to the request window when reasoning happened out of view", "[session-turn]") {
  Message hidden = step("assistant-1", Time{.created = 0, .firstToken = 20000, .streamed = 23000, .completed = 23500},
                        300, 4000);
  hidden.content = std::vector<Content>{{.type = "reasoning", .text = "Planned the patch."}, {.type = "text", .text = "Done."}};
  const std::vector<Message> messages = {input("user-1", 0), hidden};
  REQUIRE(tokensPerSecond(messages, hidden) == std::optional<double>(4300.0 / 23.0));

  const std::vector<Message> fullyStreamed = {
      input("user-1", 0),
      Message{.id = "assistant-1",
              .type = "assistant",
              .time = Time{.created = 0, .firstToken = 20000, .streamed = 23000, .completed = 23500},
              .tokens = Tokens{.output = 300, .reasoning = 4000},
              .content = std::vector<Content>{{.type = "reasoning", .text = std::string(16000, 'x')}}}};
  REQUIRE(tokensPerSecond(fullyStreamed, fullyStreamed[1]) == std::optional<double>(4300.0 / 3.0));
}

TEST_CASE("measures request throughput including reasoning without tool time", "[session-turn]") {
  const Message first = step("assistant-1", Time{.created = 6000, .streamed = 10000, .completed = 20000}, 20, 5);
  const Message final = step("assistant-2", Time{.created = 24000, .streamed = 30000, .completed = 31000}, 30, 10);
  std::vector<Message> messages = {input("user-1", 1000), first, final};
  REQUIRE(tokensPerSecond(messages, final) == std::optional<double>(6.5));
  messages[1].time.streamed = std::nullopt;
  REQUIRE_FALSE(tokensPerSecond(messages, final).has_value());
}

TEST_CASE("omits turn throughput when a stream boundary is unavailable", "[session-turn]") {
  const Message final = step("assistant-1", Time{.created = 1}, 20);
  const std::vector<Message> messages = {final};
  REQUIRE_FALSE(tokensPerSecond(messages, final).has_value());
}

TEST_CASE("measures historical footers without later inputs or incomplete steps", "[session-turn]") {
  for (const bool indexed : {false, true}) {
    const auto timed = [](const std::string &id, double created, double streamed, double completed, double output) {
      return step(id, Time{.created = created, .streamed = streamed, .completed = completed}, output, 2);
    };
    const std::vector<Message> messages = {
        timed("before-input", 0, 1000, 2000, 5),
        input("input", 3000),
        timed("first-step", 4000, 5000, 6000, 10),
        systemMessage("system", 6500),
        timed("second-step", 7000, 8000, 9000, 20),
        Message{.id = "synthetic", .type = "synthetic", .time = Time{.created = 10000}},
        timed("after-synthetic", 11000, 13000, 14000, 12),
        input("later-input", 15000),
        step("incomplete", Time{.created = 1}),
    };
    std::vector<std::pair<double, std::optional<double>>> measured;
    for (size_t index = 0; index < messages.size(); index++) {
      if (messages[index].type != "assistant") continue;
      Options options;
      if (indexed) options.index = static_cast<int64_t>(index);
      measured.emplace_back(duration(messages, messages[index], options),
                            tokensPerSecond(messages, messages[index], options));
    }
    const std::vector<std::pair<double, std::optional<double>>> expected = {
        {2000, 7}, {3000, 12}, {6000, 17}, {4000, 7}, {0, std::nullopt}};
    REQUIRE(measured == expected);
  }
}

TEST_CASE("preserves missing-anchor fallbacks without including the absent assistant's tokens", "[session-turn]") {
  const Message absent = step("absent", Time{.created = 8000, .streamed = 9000, .completed = 10000}, 900);
  const Message stored = step("stored", Time{.created = 6000, .streamed = 8000, .completed = 9000}, 20);
  const Message prompt = input("input", 5000);

  REQUIRE(duration({prompt, stored}, absent) == 5000);
  REQUIRE(tokensPerSecond({prompt, stored}, absent) == std::optional<double>(10));
  REQUIRE(duration({stored}, absent) == 2000);
  REQUIRE(tokensPerSecond({stored}, absent) == std::optional<double>(10));
  REQUIRE(duration({}, absent) == 2000);
  REQUIRE_FALSE(tokensPerSecond({}, absent).has_value());
}

TEST_CASE("measures a marker-era turn from its first prompt across steers", "[session-turn]") {
  const auto timed = [](const std::string &id, double created, double streamed, double completed, double output) {
    return step(id, Time{.created = created, .streamed = streamed, .completed = completed}, output);
  };
  const Message final = timed("second-step", 8000, 9000, 10000, 20);
  const std::vector<Message> messages = {
      input("old-input", 0),
      timed("old-step", 1000, 2000, 3000, 5),
      Message{.id = "idle-1", .type = "idle", .time = Time{.created = 3500}},
      input("input", 4000),
      timed("first-step", 5000, 6000, 7000, 10),
      input("steer", 7500),
      final,
  };
  REQUIRE_FALSE(legacy(messages));
  REQUIRE(duration(messages, final) == 6000);
  REQUIRE(tokensPerSecond(messages, final) == std::optional<double>(15));
  REQUIRE(duration(messages, final, Options{.index = 6, .legacy = true}) == 2500);
  REQUIRE(tokensPerSecond(messages, final, Options{.index = 6, .legacy = true}) == std::optional<double>(20));
}

TEST_CASE("cacheHitPercent computes prompt cache hit ratio with 0.1% precision above 99%", "[session-turn]") {
  REQUIRE_FALSE(cacheHitPercent(std::nullopt).has_value());
  REQUIRE_FALSE(cacheHitPercent(CacheTokens{.input = 0, .cache = TokenCache{0, 0}}).has_value());
  REQUIRE(cacheHitPercent(CacheTokens{.input = 1000, .cache = TokenCache{0, 0}}) == std::optional<double>(0));
  REQUIRE(cacheHitPercent(CacheTokens{.input = 100, .cache = TokenCache{900, 0}}) == std::optional<double>(90));
  REQUIRE(cacheHitPercent(CacheTokens{.input = 100, .cache = TokenCache{99900, 0}}) == std::optional<double>(99.9));
  REQUIRE(cacheHitPercent(CacheTokens{.input = 0, .cache = TokenCache{10000, 0}}) == std::optional<double>(100));
}
