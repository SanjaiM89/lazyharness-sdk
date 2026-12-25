#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/checkpoints.hpp"
#include "ai/claude_agent/fingerprint.hpp"
#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/record.hpp"
#include "ai/claude_agent/request_kind.hpp"
#include "ai/claude_agent/system_prompt.hpp"
#include "ai/claude_agent/usage.hpp"
#include "support/awaitable.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;

namespace {

bool startsWith(const std::string &value, const std::string &prefix) {
  return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

class MemoryStorage : public sync_record::Storage {
 public:
  std::map<std::string, Json> values;

  asio::awaitable<std::optional<Json>> get(const std::string &key) override {
    auto found = values.find(key);
    if (found == values.end()) co_return std::nullopt;
    co_return found->second;
  }
  asio::awaitable<void> set(const std::string &key, const Json &value) override {
    values[key] = value;
    co_return;
  }
  asio::awaitable<void> remove(const std::string &key) override {
    values.erase(key);
    co_return;
  }
  asio::awaitable<sync_record::ScanResult> scan(const std::string &prefix) override {
    sync_record::ScanResult result;
    for (const auto &[key, _] : values) {
      if (startsWith(key, prefix)) result.entries.push_back(sync_record::StorageEntry{key});
    }
    co_return result;
  }
};

}  // namespace

TEST_CASE("claude-agent record storage round-trips and removes every config folder", "[claude-agent-helpers]") {
  using namespace sync_record;
  REQUIRE(key("ses_1") == "sessions/ses_1");
  REQUIRE(key("ses_1", std::nullopt) == "sessions/ses_1");
  REQUIRE(key("ses_1", "") == "sessions/ses_1");
  REQUIRE(key("ses_1", "/config") == "sessions/ses_1:/config");

  MemoryStorage memory;
  Store store = make(memory);
  Record record;
  record.claudeSessionID = "claude-a";
  record.history = {Checkpoint{"hash-1", "uuid-1"}, Checkpoint{"hash-2", std::nullopt}};
  record.interrupted = true;

  runAwaitable(store.set("ses_1", record, "/config"));
  REQUIRE(runAwaitable(store.get("ses_1", "/config")) == std::optional<Record>(record));
  REQUIRE_FALSE(runAwaitable(store.get("ses_1")).has_value());

  runAwaitable(store.set("ses_1", Record{"claude-base", {}, false}));
  runAwaitable(store.set("ses_1", Record{"claude-other", {}, false}, "/other"));
  runAwaitable(store.remove("ses_1"));
  REQUIRE_FALSE(memory.values.count("sessions/ses_1"));
  REQUIRE_FALSE(memory.values.count("sessions/ses_1:/config"));
  REQUIRE_FALSE(memory.values.count("sessions/ses_1:/other"));
  REQUIRE_FALSE(runAwaitable(store.get("ses_1", "/config")).has_value());

  REQUIRE_FALSE(decode(Json(nullptr)).has_value());
  REQUIRE_FALSE(decode(Json{{"history", Json::array()}}).has_value());
  REQUIRE_FALSE(decode(Json{{"claudeSessionID", 1}}).has_value());
  REQUIRE_FALSE(decode(Json{{"claudeSessionID", "a"}, {"history", "bad"}}).has_value());
  REQUIRE_FALSE(decode(Json{{"claudeSessionID", "a"}, {"history", Json::array({Json{{"hash", 1}}})}}).has_value());
  REQUIRE_FALSE(decode(Json{{"claudeSessionID", "a"},
                            {"history", Json::array({Json{{"hash", "h"}, {"claudeMessageID", 1}}})}})
                  .has_value());
  REQUIRE_FALSE(decode(Json{{"claudeSessionID", "a"}, {"interrupted", "yes"}}).has_value());
  REQUIRE(decode(Json{{"claudeSessionID", "a"}}) == std::optional<Record>(Record{"a", {}, false}));
}

TEST_CASE("claude-agent checkpoints keep previous boundaries and record replies", "[claude-agent-helpers]") {
  using namespace prompt;
  Prompt value;
  value.push_back(user("First"));
  Message call;
  call.role = Role::Assistant;
  call.content.push_back(toolCallPart("call-a", "read", Json{{"path", "a"}}));
  value.push_back(call);
  value.push_back(tool({toolResultPart("call-a", "read", Json{{"type", "text"}, {"value", "A"}})}));
  value.push_back(user("Current"));

  const auto grouped = fingerprint::groups(value);
  REQUIRE(grouped.size() == 4);
  sync_record::Record previous;
  previous.claudeSessionID = "claude-a";
  previous.history = {sync_record::Checkpoint{grouped[0].hash, "prev-0"},
                      sync_record::Checkpoint{"mismatch", "prev-1"}};

  checkpoints::Input input;
  input.prompt = &value;
  input.previous = &previous;
  input.userID = "uuid-current";
  input.reply = {textPart("Done")};
  input.messageID = "msg-1";
  input.toolMessages = {{"call-a", "uuid-tool"}};

  const auto built = checkpoints::build(input);
  REQUIRE(built.size() == 5);
  REQUIRE(built[0] == sync_record::Checkpoint{grouped[0].hash, "prev-0"});
  REQUIRE(built[1] == sync_record::Checkpoint{grouped[1].hash, std::nullopt});
  REQUIRE(built[2] == sync_record::Checkpoint{grouped[2].hash, "uuid-tool"});
  REQUIRE(built[3] == sync_record::Checkpoint{grouped[3].hash, "uuid-current"});
  const auto replyHash =
      fingerprint::groups(prompt::Prompt{Message{Role::Assistant, {textPart("Done")}}})[0].hash;
  REQUIRE(built[4] == sync_record::Checkpoint{replyHash, "msg-1"});

  checkpoints::Input bare;
  bare.prompt = &value;
  REQUIRE(checkpoints::build(bare).size() == 4);
}

TEST_CASE("claude-agent system prompt options and utility text", "[claude-agent-helpers]") {
  using namespace system_prompt;
  const std::string primary =
      "<runtime_info>You are running in OpenCode through the Claude Code harness. Mention this only when asked.</runtime_info>";
  const auto defaults = make();
  REQUIRE(defaults.type == "preset");
  REQUIRE(defaults.preset == "claude_code");
  REQUIRE_FALSE(defaults.snapshot);
  REQUIRE(defaults.append == primary);

  const auto configured = make("You review code.", "Follow the repository rules.");
  REQUIRE(configured.append ==
          primary + "\n\n# Agent role (from OpenCode)\nYou review code.\n\nFollow the repository rules.");
  REQUIRE(make("", "").append == primary);

  prompt::Prompt value;
  value.push_back(prompt::system("Summarize this conversation."));
  value.push_back(prompt::system("Use one sentence."));
  value.push_back(prompt::user("First question"));
  prompt::Message assistant;
  assistant.role = prompt::Role::Assistant;
  assistant.content.push_back(prompt::reasoningPart("Private reasoning"));
  assistant.content.push_back(prompt::textPart("First answer"));
  value.push_back(assistant);
  value.push_back(prompt::user("Follow-up"));
  REQUIRE(utility(value) == "Summarize this conversation.\n\nUse one sentence.");
  REQUIRE(utility(prompt::Prompt{}).empty());
}

TEST_CASE("claude-agent usage accumulates maxima and keeps the last call context", "[claude-agent-helpers]") {
  using namespace usage;
  Accumulator accumulator = make();
  REQUIRE(accumulator.snapshot() == Snapshot{InputCounts{}, OutputCounts{0, 0, 0}});

  Usage first;
  first.input_tokens = 10;
  first.cache_read_input_tokens = 2;
  first.cache_creation_input_tokens = 3;
  first.output_tokens = 4;
  first.output_tokens_details = Details{1};
  accumulator.update("call-1", first);
  REQUIRE(accumulator.snapshot() == Snapshot{InputCounts{15, 10, 2, 3}, OutputCounts{4, 1, 3}});

  Usage lower = first;
  lower.input_tokens = 1;
  lower.output_tokens = 2;
  accumulator.update("call-1", lower);
  REQUIRE(accumulator.snapshot() == Snapshot{InputCounts{15, 10, 2, 3}, OutputCounts{4, 1, 3}});

  Usage second;
  second.input_tokens = 100;
  second.output_tokens = 3;
  accumulator.update("call-2", second);
  REQUIRE(accumulator.snapshot() == Snapshot{InputCounts{100, 100, 0, 0}, OutputCounts{7, 1, 6}});

  Usage whole;
  whole.input_tokens = 50;
  whole.output_tokens = 20;
  whole.output_tokens_details = Details{5};
  accumulator.result(whole);
  REQUIRE(accumulator.snapshot() == Snapshot{InputCounts{100, 100, 0, 0}, OutputCounts{7, 1, 6}});

  Accumulator single = make();
  single.result(whole);
  REQUIRE(single.snapshot() == Snapshot{InputCounts{50, 50, 0, 0}, OutputCounts{20, 5, 15}});

  REQUIRE(std::string(request_kind::HEADER) == "x-opencode-claude-agent-kind");
  REQUIRE(std::string(request_kind::SESSION_HEADER) == "x-opencode-session-id");
  REQUIRE(std::string(request_kind::FORK_HEADER) == "x-opencode-claude-agent-fork-source");
}
