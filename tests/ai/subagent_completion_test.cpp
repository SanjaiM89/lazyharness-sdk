#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/subagent_completion.hpp"

using namespace lazycode::ai::subagent_completion;
using lazycode::schema::job::Status;
using lazycode::schema::session_message::Assistant;
using lazycode::schema::session_message::AssistantText;
using lazycode::schema::session_message::Info;

namespace {

SubagentRecovery recovery() {
  SubagentRecovery value;
  value.parentSessionID = "ses_deliver_parent";
  value.childSessionID = "ses_deliver_child";
  value.agent = "explore";
  value.description = "Deliver report";
  return value;
}

Info assistant(const std::string &id, const std::vector<std::string> &texts) {
  Assistant message;
  message.base.id = id;
  message.agent = "build";
  message.model = {"model", "provider", std::nullopt};
  for (const auto &text : texts) {
    AssistantText part;
    part.text = text;
    message.content.push_back(part);
  }
  return message;
}

}  // namespace

TEST_CASE("leaves the report body unchanged when no background work runs", "[subagent-completion]") {
  REQUIRE(formatBody("Report body", "ses_child") == "Report body");
  REQUIRE(formatBody("Report body", "ses_child", std::vector<RunningBackgroundItem>{}) == "Report body");
}

TEST_CASE("formats shell, image, and subagent items with descendant session context", "[subagent-completion]") {
  const std::string child = "ses_child";
  const std::string grandchild = "ses_grandchild";
  const std::string other = "ses_other";
  REQUIRE(formatBody("Report body", child,
                     std::vector<RunningBackgroundItem>{
                         RunningShell{child, "shell_1", "bun test\n  --watch"},
                         RunningShell{grandchild, "shell_2", "  echo   hi  "},
                         RunningImage{child, "/tmp/chart.png", "openai/gpt-image-1"},
                         RunningImage{other, "/tmp/other.png", "acme/image"},
                         RunningSubagent{child, grandchild, "explore", "Audit\n routes"},
                     }) ==
          "Report body\n\nBackground work still running:\n"
          "- shell (shell_1): bun test --watch\n"
          "- shell (shell_2, in ses_grandchild): echo hi\n"
          "- image (openai/gpt-image-1): /tmp/chart.png\n"
          "- image (acme/image, in ses_other): /tmp/other.png\n"
          "- subagent (explore, sessionID: ses_grandchild): Audit routes");
  REQUIRE(line(RunningCodeMode{child, "job_1"}, child) == "- Code Mode script (job_1)");
  REQUIRE(line(RunningCodeMode{grandchild, "job_1"}, child) == "- Code Mode script (job_1, in ses_grandchild)");
  REQUIRE(line(RunningVideo{other, "/tmp/clip.mp4"}, child) == "- video (/tmp/clip.mp4, in ses_other)");
  REQUIRE(line(RunningVideo{child, "/tmp/clip.mp4"}, child) == "- video (/tmp/clip.mp4)");
  REQUIRE(line(RunningSubagent{other, grandchild, "explore", "Audit\n routes"}, other) ==
          "- subagent (explore, sessionID: ses_grandchild): Audit routes");
}

TEST_CASE("joins texts of several assistant messages with a blank line and returns NO_TEXT when empty", "[subagent-completion]") {
  REQUIRE(texts({}) == NO_TEXT);
  REQUIRE(texts({assistant("msg_1", {"First", "Same turn"}), assistant("msg_2", {})}) == "First\n\nSame turn");
  REQUIRE(texts({assistant("msg_1", {"First"}), assistant("msg_2", {"Second"})}) == "First\n\nSecond");
  REQUIRE(text(assistant("msg_1", {})) == NO_TEXT);
  REQUIRE(text(assistant("msg_1", {"Only"})) == "Only");
  REQUIRE(text(static_cast<const Info *>(nullptr)) == NO_TEXT);
  REQUIRE(clean("  bun \n\t test  ") == "bun test");
  REQUIRE(lazycode::ai::subagent_completion::truncate(std::string("abcdef"), 4) == std::string("abc\xE2\x80\xA6"));
  REQUIRE(lazycode::ai::subagent_completion::truncate(std::string("abc"), 4) == std::string("abc"));
  REQUIRE(lazycode::ai::subagent_completion::truncate(std::string("\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80"), 2) == std::string("\xF0\x9F\x98\x80\xE2\x80\xA6"));
}

TEST_CASE("hides a recorded outstanding snapshot when delivered with join enabled", "[subagent-completion]") {
  const std::string notificationID = "msg_notify";
  DeliverInput input;
  input.status = Status::completed;
  input.output = "Joined result";
  input.notificationID = notificationID;
  input.recovery = recovery();
  input.recovery.outstanding = std::vector<RunningBackgroundItem>{RunningShell{"ses_deliver_child", "shell_1", "bun test"}};
  const Delivery delivery = deliver(input, DeliverOptions{.join = true});
  REQUIRE(delivery.synthetic.has_value());
  const auto &sent = *delivery.synthetic;
  REQUIRE(sent.id == std::optional<std::string>(notificationID));
  REQUIRE(sent.sessionID == "ses_deliver_parent");
  REQUIRE(sent.description == std::optional<std::string>("Deliver report"));
  REQUIRE(sent.text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"completed\" "
          "description=\"Deliver report\">\n"
          "Joined result\n"
          "</background-result>");
  REQUIRE(sent.text.find("Background work still running:") == std::string::npos);
  REQUIRE(sent.text.find("state=\"running\"") == std::string::npos);
  REQUIRE(delivery.completedBackground == std::optional<std::string>(notificationID));
}

TEST_CASE("labels a completed report with pending background work as running, only in the model text", "[subagent-completion]") {
  const std::string notificationID = "msg_notify";
  std::vector<SyntheticInput> sent;
  std::vector<std::string> completed;

  auto send = [&](const std::optional<std::string> &output, const std::optional<std::string> &error, Status status,
                  const std::optional<std::string> &id, std::optional<std::vector<RunningBackgroundItem>> outstanding) {
    DeliverInput input;
    input.status = status;
    input.output = output;
    input.error = error;
    input.notificationID = id;
    input.recovery = recovery();
    input.recovery.outstanding = std::move(outstanding);
    Delivery delivery = deliver(input);
    if (delivery.synthetic) sent.push_back(*delivery.synthetic);
    if (delivery.completedBackground) completed.push_back(*delivery.completedBackground);
  };

  send("All green", std::nullopt, Status::completed, notificationID,
       std::vector<RunningBackgroundItem>{RunningShell{"ses_deliver_child", "shell_1", "bun test"}});
  send(std::nullopt, "boom", Status::error, std::nullopt, std::nullopt);
  send(std::nullopt, std::nullopt, Status::cancelled, std::nullopt, std::nullopt);
  send(std::nullopt, std::nullopt, Status::running, std::nullopt, std::nullopt);
  send("All done", std::nullopt, Status::completed, std::nullopt, std::nullopt);

  REQUIRE(sent.size() == 4);
  REQUIRE(sent[0].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"running\" "
          "description=\"Deliver report\">\n"
          "All green\n"
          "\n"
          "Background work still running:\n"
          "- shell (shell_1): bun test\n"
          "</background-result>");
  REQUIRE(sent[0].metadata.has_value());
  REQUIRE((*sent[0].metadata).at("state") == std::string("completed"));
  REQUIRE((*sent[0].metadata).at("source") == std::string("subagent"));
  REQUIRE((*sent[0].metadata).at("childID") == std::string("ses_deliver_child"));
  REQUIRE((*sent[0].metadata).at("agent") == std::string("explore"));
  REQUIRE(sent[3].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"completed\" "
          "description=\"Deliver report\">\n"
          "All done\n"
          "</background-result>");
  REQUIRE(sent[1].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"error\" "
          "description=\"Deliver report\">\n"
          "boom\n"
          "</background-result>");
  REQUIRE(sent[2].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"cancelled\" "
          "description=\"Deliver report\">\n"
          "Subagent cancelled\n"
          "</background-result>");
  REQUIRE(completed == std::vector<std::string>{notificationID});
}

TEST_CASE("preserves a pre-formatted cancelled body so restart replay keeps running-work context", "[subagent-completion]") {
  const std::string notificationID = "msg_notify";
  std::vector<SyntheticInput> sent;
  const std::string body = std::string("Subagent cancelled") + "\n\nBackground work still running:\n- shell (shell_1): bun test";
  DeliverInput first;
  first.status = Status::cancelled;
  first.output = body;
  first.notificationID = notificationID;
  first.recovery = recovery();
  Delivery one = deliver(first);
  if (one.synthetic) sent.push_back(*one.synthetic);
  DeliverInput second;
  second.status = Status::cancelled;
  second.error = "Cancel failed";
  second.recovery = recovery();
  Delivery two = deliver(second);
  if (two.synthetic) sent.push_back(*two.synthetic);

  REQUIRE(sent[0].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"cancelled\" "
          "description=\"Deliver report\">\n" +
              body + "\n</background-result>");
  REQUIRE(sent[1].text ==
          "<background-result kind=\"subagent\" sessionID=\"ses_deliver_child\" state=\"cancelled\" "
          "description=\"Deliver report\">\n"
          "Cancel failed\n"
          "</background-result>");
}
