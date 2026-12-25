#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/client_usage.hpp"

using namespace lazycode;
using lazycode::util::client_usage::lastAssistantWithUsage;
using schema::session_message::Info;

namespace {

Info assistant(const std::string &id, double input) {
  schema::session_message::Assistant message;
  message.base.id = id;
  message.agent = "build";
  message.model = schema::model::Ref{"model", "provider", std::nullopt};
  message.tokens = schema::token_usage::Info{input, 0, 0, {0, 0}};
  message.time.created = 0;
  return message;
}

Info completedCompaction(const std::string &id) {
  schema::session_message::CompactionCompleted compaction;
  compaction.base.id = id;
  compaction.reason = schema::session_message::CompactionReason::manual;
  compaction.summary = "Current state";
  compaction.base.time.created = 0;
  return schema::session_message::Compaction{compaction};
}

}  // namespace

TEST_CASE("tracks usage across undo and redo boundaries", "[solid-usage]") {
  const std::vector<Info> messages{assistant("msg_z", 10), assistant("msg_a", 30)};
  REQUIRE(lastAssistantWithUsage(messages)->tokens->input == 30);
  REQUIRE(lastAssistantWithUsage(messages, "msg_a")->tokens->input == 10);
  REQUIRE(lastAssistantWithUsage(messages, "msg_missing") == nullptr);
  REQUIRE(lastAssistantWithUsage(messages)->tokens->input == 30);
}

TEST_CASE("resets usage at completed compaction until the next assistant reports it", "[solid-usage]") {
  std::vector<Info> messages{assistant("msg_before", 30), completedCompaction("msg_compaction")};
  REQUIRE(lastAssistantWithUsage(messages) == nullptr);
  messages.push_back(assistant("msg_after", 5));
  REQUIRE(lastAssistantWithUsage(messages)->tokens->input == 5);
}
