#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "schema/job.hpp"
#include "schema/job_list.hpp"
#include "schema/job_recovery.hpp"
#include "schema/shell_persistent.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::job_list;

namespace {

job_recovery::Recovery recovery(const Json &value) { return decodeSync<job_recovery::Recovery>(value); }

Json shellRecovery(std::optional<bool> persistent = std::nullopt) {
  Json out{{"kind", "shell"},
           {"sessionID", "ses_shell_session"},
           {"shellID", "sh_1"},
           {"command", "serve"}};
  if (persistent) out["persistent"] = *persistent;
  return out;
}

std::string itemId(const job::Info &value) {
  return std::visit([](const auto &item) { return item.base.id; }, value);
}

std::string itemKind(const job::Info &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, job::Shell>) return std::string("shell");
        if constexpr (std::is_same_v<T, job::Subagent>) return std::string("subagent");
        if constexpr (std::is_same_v<T, job::Image>) return std::string("image");
        if constexpr (std::is_same_v<T, job::Video>) return std::string("video");
        return std::string("codemode");
      },
      value);
}

Info liveInfo(std::string id, std::string notificationID = "") {
  Info info;
  info.id = std::move(id);
  info.type = "test";
  info.status = job::Status::running;
  info.started_at = 10;
  if (!notificationID.empty()) info.notificationID = std::move(notificationID);
  return info;
}

}  // namespace

TEST_CASE("maps job recovery records to listed job items", "[job-list]") {
  Info info = liveInfo("job_1");
  info.title = "build";
  info.status = job::Status::completed;
  info.started_at = 100;
  info.completed_at = 200;
  info.progress = job::Progress{0.5, 2.0, "halfway", "rendering", 5.0, std::vector<std::string>{"preview.png"}};

  const job::Info shellTrue = item(info, recovery(shellRecovery(true)));
  REQUIRE(std::holds_alternative<job::Shell>(shellTrue));
  const job::Shell &shell = std::get<job::Shell>(shellTrue);
  CHECK(shell.base.id == "job_1");
  CHECK(shell.base.sessionID == "ses_shell_session");
  CHECK(shell.base.status == job::Status::completed);
  CHECK(shell.base.title == std::optional<std::string>("build"));
  CHECK(shell.base.time.started == 100);
  CHECK(shell.base.time.completed == std::optional<double>(200));
  REQUIRE(shell.base.progress.has_value());
  CHECK(shell.base.progress->message == std::optional<std::string>("halfway"));
  CHECK(shell.shellID == "sh_1");
  CHECK(shell.command == "serve");
  CHECK(shell.persistent == std::optional<bool>(true));
  const Json encodedTrue = encode(shellTrue);
  CHECK(encodedTrue["kind"] == "shell");
  CHECK(encodedTrue["persistent"] == true);
  CHECK(encodedTrue["progress"]["total"] == 2.0);

  const job::Info shellFalse = item(info, recovery(shellRecovery(false)));
  REQUIRE(std::holds_alternative<job::Shell>(shellFalse));
  CHECK(std::get<job::Shell>(shellFalse).persistent == std::optional<bool>(false));
  const Json encodedFalse = encode(shellFalse);
  CHECK(encodedFalse.contains("persistent"));
  CHECK(encodedFalse["persistent"] == false);

  const job::Info shellAbsent = item(info, recovery(shellRecovery()));
  REQUIRE(std::holds_alternative<job::Shell>(shellAbsent));
  CHECK_FALSE(std::get<job::Shell>(shellAbsent).persistent.has_value());
  CHECK_FALSE(encode(shellAbsent).contains("persistent"));

  CHECK_FALSE(shell_persistent::present(shell_persistent::Marker{}).persistent.has_value());
  CHECK(shell_persistent::present(shell_persistent::Marker{false}).persistent == std::optional<bool>(false));
  CHECK(shell_persistent::present(shell_persistent::Marker{true}).persistent == std::optional<bool>(true));

  Info bare = liveInfo("job_sub");
  const job::Info subagent = item(
      bare, recovery(Json{{"kind", "subagent"},
                          {"childSessionID", "ses_child"},
                          {"agent", "general"},
                          {"description", "work"},
                          {"parentSessionID", "ses_parent"}}));
  REQUIRE(std::holds_alternative<job::Subagent>(subagent));
  const job::Subagent &sub = std::get<job::Subagent>(subagent);
  CHECK(sub.base.sessionID == "ses_parent");
  CHECK(sub.childSessionID == "ses_child");
  CHECK(sub.agent == "general");
  CHECK(sub.description == "work");
  CHECK_FALSE(sub.base.title.has_value());
  CHECK_FALSE(sub.base.time.completed.has_value());
  CHECK_FALSE(sub.base.progress.has_value());

  const job::Info image = item(
      bare, recovery(Json{{"kind", "image"}, {"sessionID", "ses_img"}, {"path", "out.png"}, {"model", "openai/gpt-image-1"}}));
  REQUIRE(std::holds_alternative<job::Image>(image));
  CHECK(std::get<job::Image>(image).base.sessionID == "ses_img");
  CHECK(std::get<job::Image>(image).path == "out.png");
  CHECK(std::get<job::Image>(image).model == "openai/gpt-image-1");

  const job::Info video = item(
      bare, recovery(Json{{"kind", "video"},
                          {"sessionID", "ses_video"},
                          {"path", "out.mp4"},
                          {"videoID", "video_0123456789abABCDEFGHIJKLMN"}}));
  REQUIRE(std::holds_alternative<job::Video>(video));
  CHECK(std::get<job::Video>(video).base.sessionID == "ses_video");
  CHECK(std::get<job::Video>(video).path == "out.mp4");
  CHECK_FALSE(encode(video).contains("videoID"));

  const job::Info codemode = item(
      bare, recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_code"}, {"jobID", "sh_job"}}));
  REQUIRE(std::holds_alternative<job::CodeMode>(codemode));
  CHECK(std::get<job::CodeMode>(codemode).base.sessionID == "ses_code");
  CHECK_FALSE(encode(codemode).contains("jobID"));
  const Json encodedBare = encode(codemode);
  CHECK(encodedBare["kind"] == "codemode");
  CHECK_FALSE(encodedBare.contains("title"));
  CHECK_FALSE(encodedBare.contains("progress"));
}

TEST_CASE("reads background jobs merging live entries in active insertion order", "[job-list]") {
  auto row = [](std::string notificationID, std::string id, double created, double updated, job::Status status,
                const Json &storedRecovery, std::optional<std::string> title = std::nullopt) {
    Row out;
    out.notification_id = std::move(notificationID);
    out.id = std::move(id);
    out.session_id = "ses_session";
    out.kind = "shell";
    out.title = std::move(title);
    out.status = status;
    out.recovery = storedRecovery;
    out.time_created = created;
    out.time_updated = updated;
    return out;
  };

  std::vector<Row> rows;
  rows.push_back(row("msg_b", "job_live", 100, 150, job::Status::error, shellRecovery(true), "stored A"));
  rows.push_back(row("msg_a", "job_old", 100, 120, job::Status::cancelled,
                     Json{{"kind", "image"},
                          {"sessionID", "ses_old"},
                          {"path", "b.png"},
                          {"model", "model-b"}},
                     "stored B"));
  rows.push_back(row("msg_c", "job_run", 200, 250, job::Status::running, shellRecovery(), "running"));
  rows.push_back(row("msg_bad", "job_bad", 50, 60, job::Status::completed, Json{{"kind", "unknown"}}));
  rows.push_back(row("msg_d", "job_next", 300, 350, job::Status::completed,
                     Json{{"kind", "codemode"}, {"sessionID", "ses_next"}, {"jobID", "sh_next"}}, "stored next"));

  Active active;
  Live sameGeneration;
  sameGeneration.info = liveInfo("job_live", "msg_b");
  sameGeneration.info.status = job::Status::completed;
  sameGeneration.info.title = "live A";
  sameGeneration.info.started_at = 99;
  sameGeneration.info.completed_at = 200;
  sameGeneration.info.progress = job::Progress{1.0, std::nullopt, "done", std::nullopt, std::nullopt, std::nullopt};
  active.set("job_live", sameGeneration);

  Live wrongGeneration;
  wrongGeneration.info = liveInfo("job_next", "msg_old");
  wrongGeneration.info.title = "live old";
  wrongGeneration.info.progress = job::Progress{0.1, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt};
  wrongGeneration.isBackgrounded = true;
  wrongGeneration.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_next"}, {"jobID", "sh_next"}});
  active.set("job_next", wrongGeneration);

  Live consumed;
  consumed.info = liveInfo("job_consumed", "msg_c1");
  consumed.isBackgrounded = true;
  consumed.consumed = true;
  consumed.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_x"}, {"jobID", "sh_x"}});
  active.set("job_consumed", consumed);

  Live settling;
  settling.info = liveInfo("job_settling", "msg_c2");
  settling.isBackgrounded = true;
  settling.settling = true;
  settling.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_x"}, {"jobID", "sh_x"}});
  active.set("job_settling", settling);

  Live foreground;
  foreground.info = liveInfo("job_foreground", "msg_c3");
  foreground.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_x"}, {"jobID", "sh_x"}});
  active.set("job_foreground", foreground);

  Live noRecovery;
  noRecovery.info = liveInfo("job_norecovery", "msg_c4");
  noRecovery.isBackgrounded = true;
  active.set("job_norecovery", noRecovery);

  Live seen;
  seen.info = liveInfo("job_seen", "msg_a");
  seen.isBackgrounded = true;
  seen.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_x"}, {"jobID", "sh_x"}});
  active.set("job_seen", seen);

  Live extra;
  extra.info = liveInfo("job_extra", "msg_x");
  extra.info.status = job::Status::error;
  extra.info.title = "extra";
  extra.info.started_at = 400;
  extra.info.completed_at = 450;
  extra.isBackgrounded = true;
  extra.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_extra"}, {"jobID", "sh_extra"}});
  active.set("job_extra", extra);

  Live noNotice;
  noNotice.info = liveInfo("job_no_notice");
  noNotice.isBackgrounded = true;
  noNotice.recovery = recovery(Json{{"kind", "codemode"}, {"sessionID", "ses_no_notice"}, {"jobID", "sh_extra"}});
  active.set("job_no_notice", noNotice);

  const std::vector<job::Info> items = read(rows, active);
  REQUIRE(items.size() == 7);
  CHECK(itemId(items[0]) == "job_old");
  CHECK(itemId(items[1]) == "job_live");
  CHECK(itemId(items[2]) == "job_run");
  CHECK(itemId(items[3]) == "job_next");
  CHECK(itemId(items[4]) == "job_next");
  CHECK(itemId(items[5]) == "job_extra");
  CHECK(itemId(items[6]) == "job_no_notice");

  REQUIRE(std::holds_alternative<job::Image>(items[0]));
  const job::Image &oldImage = std::get<job::Image>(items[0]);
  CHECK(oldImage.base.status == job::Status::cancelled);
  CHECK(oldImage.base.time.started == 100);
  CHECK(oldImage.base.time.completed == std::optional<double>(120));
  CHECK(oldImage.base.title == std::optional<std::string>("stored B"));
  CHECK_FALSE(oldImage.base.progress.has_value());

  REQUIRE(std::holds_alternative<job::Shell>(items[1]));
  const job::Shell &liveShell = std::get<job::Shell>(items[1]);
  CHECK(liveShell.base.status == job::Status::completed);
  CHECK(liveShell.base.title == std::optional<std::string>("live A"));
  CHECK(liveShell.base.time.started == 100);
  CHECK(liveShell.base.time.completed == std::optional<double>(200));
  REQUIRE(liveShell.base.progress.has_value());
  CHECK(liveShell.base.progress->message == std::optional<std::string>("done"));
  CHECK(liveShell.persistent == std::optional<bool>(true));

  REQUIRE(std::holds_alternative<job::Shell>(items[2]));
  const job::Shell &runningShell = std::get<job::Shell>(items[2]);
  CHECK(runningShell.base.status == job::Status::running);
  CHECK_FALSE(runningShell.base.time.completed.has_value());
  CHECK(runningShell.base.title == std::optional<std::string>("running"));

  REQUIRE(std::holds_alternative<job::CodeMode>(items[3]));
  const job::CodeMode &next = std::get<job::CodeMode>(items[3]);
  CHECK(next.base.status == job::Status::completed);
  CHECK(next.base.title == std::optional<std::string>("stored next"));
  CHECK(next.base.time.completed == std::optional<double>(350));
  CHECK_FALSE(next.base.progress.has_value());

  REQUIRE(std::holds_alternative<job::CodeMode>(items[4]));
  const job::CodeMode &oldLive = std::get<job::CodeMode>(items[4]);
  CHECK(oldLive.base.status == job::Status::running);
  CHECK(oldLive.base.title == std::optional<std::string>("live old"));
  CHECK(oldLive.base.time.started == 10);
  CHECK_FALSE(oldLive.base.time.completed.has_value());
  REQUIRE(oldLive.base.progress.has_value());
  CHECK(oldLive.base.progress->progress == std::optional<double>(0.1));
  CHECK(oldLive.base.sessionID == "ses_next");

  REQUIRE(std::holds_alternative<job::CodeMode>(items[5]));
  const job::CodeMode &extraItem = std::get<job::CodeMode>(items[5]);
  CHECK(extraItem.base.status == job::Status::error);
  CHECK(extraItem.base.title == std::optional<std::string>("extra"));
  CHECK(extraItem.base.time.started == 400);
  CHECK(extraItem.base.time.completed == std::optional<double>(450));
  CHECK(extraItem.base.sessionID == "ses_extra");

  REQUIRE(std::holds_alternative<job::CodeMode>(items[6]));
  CHECK(std::get<job::CodeMode>(items[6]).base.sessionID == "ses_no_notice");
  CHECK(itemKind(items[6]) == "codemode");
}

TEST_CASE("keeps active job map insertion order on replacement", "[job-list]") {
  Active active;
  Live first;
  first.info = liveInfo("job_1");
  first.info.title = "first";
  active.set("job_1", first);

  Live second;
  second.info = liveInfo("job_2");
  active.set("job_2", second);

  Live replacement;
  replacement.info = liveInfo("job_1");
  replacement.info.title = "replacement";
  active.set("job_1", replacement);

  REQUIRE(active.entries().size() == 2);
  CHECK(active.entries()[0].first == "job_1");
  CHECK(active.entries()[0].second.info.title == std::optional<std::string>("replacement"));
  CHECK(active.entries()[1].first == "job_2");
  REQUIRE(active.get("job_1") != nullptr);
  CHECK(active.get("job_1")->info.title == std::optional<std::string>("replacement"));
  CHECK(active.get("missing") == nullptr);
}
