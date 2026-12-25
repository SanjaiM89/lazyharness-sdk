#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/compaction_background.hpp"
#include "ai/compaction_subagents.hpp"
#include "schema/job_recovery.hpp"
#include "schema/session_message.hpp"

using namespace lazycode::ai;
using lazycode::schema::Json;
using lazycode::schema::job_recovery::CodeMode;
using lazycode::schema::job_recovery::Image;
using lazycode::schema::job_recovery::OutstandingItem;
using lazycode::schema::job_recovery::Recovery;
using lazycode::schema::job_recovery::Shell;
using lazycode::schema::job_recovery::SubagentRecovery;
using lazycode::schema::job_recovery::Video;
using lazycode::schema::job_recovery::VideoRecovery;
using lazycode::schema::session_message::CompactionCompleted;
using lazycode::schema::session_message::Metadata;

namespace {

CompactionCompleted compactionWith(Metadata metadata) {
  CompactionCompleted message;
  message.base.id = "msg_checkpoint";
  message.base.metadata = std::move(metadata);
  return message;
}

VideoRecovery videoRecovery(const std::string &sessionID, const std::string &path) {
  VideoRecovery value;
  value.sessionID = sessionID;
  value.path = path;
  value.videoID = "vid_1";
  return value;
}

}  // namespace

TEST_CASE("compaction background collect lists only the session's own running work", "[compaction-lists]") {
  const std::string parent = "ses_parent";
  const std::vector<Recovery> running = {
      Shell{parent, "sh_1", "  bun \n\t dev  ", std::optional<bool>(true)},
      Shell{"ses_other", "sh_other", "echo other", std::nullopt},
      Shell{"ses_child", "sh_child", "echo child", std::nullopt},
      Image{parent, "/tmp/chart.png", "acme/image"},
      CodeMode{parent, "job_1"},
      videoRecovery(parent, "/tmp/clip.mp4"),
      SubagentRecovery{"ses_child", "explore", "Find routes", parent, std::nullopt, std::nullopt},
  };

  const auto items = compaction_background::collect(running, parent);
  REQUIRE(items.size() == 4);
  REQUIRE(std::holds_alternative<Shell>(items[0]));
  const auto &shell = std::get<Shell>(items[0]);
  REQUIRE(shell.sessionID == parent);
  REQUIRE(shell.shellID == "sh_1");
  REQUIRE(shell.command == "bun dev");
  REQUIRE(shell.persistent == std::optional<bool>(true));

  REQUIRE(std::holds_alternative<Image>(items[1]));
  REQUIRE(std::get<Image>(items[1]) == Image{parent, "/tmp/chart.png", "acme/image"});
  REQUIRE(std::holds_alternative<CodeMode>(items[2]));
  REQUIRE(std::get<CodeMode>(items[2]) == CodeMode{parent, "job_1"});

  // Recovery video rows project to the lighter outstanding item shape.
  REQUIRE(std::holds_alternative<Video>(items[3]));
  REQUIRE(std::get<Video>(items[3]) == Video{parent, "/tmp/clip.mp4"});

  REQUIRE(compaction_background::collect({}, parent).empty());
  REQUIRE(compaction_background::collect({SubagentRecovery{"ses_child", "explore", "Find", parent, std::nullopt,
                                                             std::nullopt}},
                                         parent)
              .empty());
}

TEST_CASE("compaction background collect caps listed jobs and trims long shell commands", "[compaction-lists]") {
  const std::string parent = "ses_parent";
  std::vector<Recovery> running;
  for (int index = 0; index < 25; index++) {
    running.push_back(Shell{parent, "sh_" + std::to_string(index), "job " + std::to_string(index), std::nullopt});
  }
  const auto capped = compaction_background::collect(running, parent);
  REQUIRE(capped.size() == compaction_background::MAX);
  REQUIRE(compaction_background::MAX == 20);
  REQUIRE(std::get<Shell>(capped.front()).shellID == "sh_0");
  REQUIRE(std::get<Shell>(capped.back()).shellID == "sh_19");

  std::string repeated;
  for (int index = 0; index < 500; index++) repeated += "print(1)\n";
  const std::vector<Recovery> longRunning = {
      Shell{parent, "sh_long", "python - <<'EOF'\n" + repeated + "EOF", std::nullopt}};
  const auto trimmed = compaction_background::collect(longRunning, parent);
  REQUIRE(trimmed.size() == 1);
  std::string exact = "python - <<'EOF'";
  for (int index = 0; index < 20; index++) exact += " print(1)";
  exact += " pr\xE2\x80\xA6";
  REQUIRE(std::get<Shell>(trimmed[0]).command == exact);
  REQUIRE(compaction_background::MAX_COMMAND_CHARS == 200);
}

TEST_CASE("compaction background format renders the checkpoint block or nothing", "[compaction-lists]") {
  CompactionCompleted empty;
  REQUIRE(compaction_background::format(empty).empty());
  REQUIRE(compaction_background::format(compactionWith(Metadata{})).empty());
  REQUIRE(compaction_background::format(compactionWith(Metadata{{"background", Json::array()}})).empty());
  REQUIRE(compaction_background::format(compactionWith(Metadata{{"background", "nope"}})).empty());
  REQUIRE(compaction_background::format(compactionWith(Metadata{{"background", nullptr}})).empty());

  // One invalid entry invalidates the whole decoded array, as Schema.Array does.
  REQUIRE(compaction_background::format(compactionWith(Metadata{{"background", Json::array({
                                                                       Json{{"kind", "shell"},
                                                                            {"sessionID", "ses_parent"},
                                                                            {"shellID", "sh_1"},
                                                                            {"command", "bun dev"}},
                                                                       Json{{"kind", "unknown"},
                                                                            {"sessionID", "ses_parent"}},
                                                                   })}}))
              .empty());

  const auto simple = compaction_background::format(compactionWith(Metadata{
      {"background", Json::array({Json{{"kind", "shell"},
                                       {"sessionID", "ses_parent"},
                                       {"shellID", "sh_dev"},
                                       {"command", "bun dev"}}})}}));
  REQUIRE(simple == "<background-work>\n- shell (sh_dev): bun dev\n</background-work>");

  const auto mixed = compaction_background::format(compactionWith(Metadata{
      {"background",
       Json::array({
           Json{{"kind", "shell"},
                {"sessionID", "ses_parent"},
                {"shellID", "sh_1"},
                {"command", "echo   hi\nnow"}},
           Json{{"kind", "image"},
                {"sessionID", "ses_parent"},
                {"path", "/tmp/chart.png"},
                {"model", "acme/image"}},
           Json{{"kind", "video"}, {"sessionID", "ses_parent"}, {"path", "/tmp/clip.mp4"}},
           Json{{"kind", "codemode"}, {"sessionID", "ses_parent"}, {"jobID", "job_1"}},
           Json{{"kind", "subagent"},
                {"sessionID", "ses_parent"},
                {"childSessionID", "ses_child"},
                {"agent", "explore"},
                {"description", "Audit\n routes"}},
       })}}));
  REQUIRE(mixed ==
          "<background-work>\n"
          "- shell (sh_1): echo hi now\n"
          "- image (acme/image): /tmp/chart.png\n"
          "- video (/tmp/clip.mp4)\n"
          "- Code Mode script (job_1)\n"
          "- subagent (explore, sessionID: ses_child): Audit routes\n"
          "</background-work>");
}

TEST_CASE("compaction subagents format renders entries with agent and title rules", "[compaction-lists]") {
  using compaction_subagents::Entry;
  REQUIRE(compaction_subagents::MAX == 20);
  REQUIRE(compaction_subagents::MAX_IDLE == 10);
  REQUIRE(compaction_subagents::MAX_TITLE_CHARS == 120);

  REQUIRE(compaction_subagents::formatEntry(Entry{"ses_child", "explore", "Search", "running"}) ==
          "- ses_child (explore, running): Search");
  REQUIRE(compaction_subagents::formatEntry(Entry{"ses_child", std::nullopt, std::nullopt, "idle"}) ==
          "- ses_child (idle)");
  REQUIRE(compaction_subagents::formatEntry(Entry{"ses_child", "", "", "running"}) == "- ses_child (running)");

  CompactionCompleted empty;
  REQUIRE(compaction_subagents::format(empty).empty());
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{})).empty());
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{{"subagents", Json::array()}})).empty());
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{{"subagents", Json::object()}})).empty());

  const auto formatted = compaction_subagents::format(compactionWith(Metadata{
      {"subagents",
       Json::array({
           Json{{"id", "ses_child"},
                {"agent", "explore"},
                {"title", "Search"},
                {"status", "running"},
                {"extra", true}},
           Json{{"id", "ses_child_idle"}, {"status", "idle"}},
           Json{{"id", "ses_child_empty"}, {"agent", ""}, {"title", ""}, {"status", "idle"}},
       })}}));
  REQUIRE(formatted ==
          "<subagents>\n"
          "- ses_child (explore, running): Search\n"
          "- ses_child_idle (idle)\n"
          "- ses_child_empty (idle)\n"
          "</subagents>");

  // Invalid id or status invalidates the full list.
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{
                                               {"subagents", Json::array({Json{{"id", "child"}, {"status", "idle"}}})}}))
              .empty());
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{
                                               {"subagents",
                                                Json::array({Json{{"id", "ses_child"}, {"status", "paused"}}})}}))
              .empty());
  REQUIRE(compaction_subagents::format(compactionWith(Metadata{
                                               {"subagents",
                                                Json::array({Json{{"id", "ses_child"}, {"status", "running"}},
                                                             Json{{"id", "bad"}, {"status", "running"}}})}}))
              .empty());
}

TEST_CASE("compaction list notes explain their checkpoint tags", "[compaction-lists]") {
  REQUIRE(compaction_background::NOTE ==
          "<background-work> lists this session's background jobs that were running when this checkpoint was "
          "written; each sends a <background-result> when it finishes.");
  REQUIRE(compaction_subagents::NOTE ==
          "<subagents> lists this session's direct subagent sessions, with their status when this checkpoint was "
          "written; a subagent whose own background work is still going counts as running.");
}
