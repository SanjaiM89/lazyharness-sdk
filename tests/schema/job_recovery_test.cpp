#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>
#include <vector>

#include "schema/job_recovery.hpp"
#include "schema/shell_persistent.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::job_recovery;

TEST_CASE("job recovery decodes legacy shell rows and round-trips the persistent marker", "[job-recovery]") {
  const Json legacy = {{"kind", "shell"},
                       {"sessionID", "ses_persistent_shell"},
                       {"shellID", "sh_legacy"},
                       {"command", "serve"}};
  const auto decoded = decode<Recovery>(legacy);
  REQUIRE(decoded.hasValue());
  REQUIRE(std::holds_alternative<Shell>(decoded.value()));
  const Shell &shell = std::get<Shell>(decoded.value());
  CHECK(shell.sessionID == "ses_persistent_shell");
  CHECK(shell.shellID == "sh_legacy");
  CHECK(shell.command == "serve");
  CHECK_FALSE(shell.persistent.has_value());
  const Json encoded = encode(decoded.value());
  CHECK(encoded == legacy);
  CHECK_FALSE(encoded.contains("persistent"));
  CHECK_FALSE(shell_persistent::isMarked(encoded));

  Json marked = legacy;
  marked["persistent"] = true;
  const auto markedDecoded = decode<Recovery>(marked);
  REQUIRE(markedDecoded.hasValue());
  REQUIRE(std::holds_alternative<Shell>(markedDecoded.value()));
  CHECK(std::get<Shell>(markedDecoded.value()).persistent == std::optional<bool>(true));
  const Json encodedMarked = encode(markedDecoded.value());
  CHECK(encodedMarked == marked);
  CHECK(shell_persistent::isMarked(encodedMarked));

  Json explicitlyFalse = legacy;
  explicitlyFalse["persistent"] = false;
  const auto falseDecoded = decode<Recovery>(explicitlyFalse);
  REQUIRE(falseDecoded.hasValue());
  REQUIRE(std::holds_alternative<Shell>(falseDecoded.value()));
  CHECK(std::get<Shell>(falseDecoded.value()).persistent == std::optional<bool>(false));
  const Json encodedFalse = encode(falseDecoded.value());
  CHECK(encodedFalse.contains("persistent"));
  CHECK(encodedFalse["persistent"] == false);
  CHECK(encodedFalse == explicitlyFalse);
  CHECK_FALSE(shell_persistent::isMarked(encodedFalse));
}

TEST_CASE("outstanding items decode and encode every background work kind", "[job-recovery]") {
  const std::vector<Json> values = {
      Json{{"kind", "shell"},
           {"sessionID", "ses_outstanding"},
           {"shellID", "sh_1"},
           {"command", "sleep 1"},
           {"persistent", true}},
      Json{{"kind", "image"},
           {"sessionID", "ses_outstanding"},
           {"path", "out.png"},
           {"model", "openai/gpt-image-1"}},
      Json{{"kind", "video"}, {"sessionID", "ses_outstanding"}, {"path", "out.mp4"}},
      Json{{"kind", "codemode"}, {"sessionID", "ses_outstanding"}, {"jobID", "sh_job"}},
      Json{{"kind", "subagent"},
           {"sessionID", "ses_outstanding"},
           {"childSessionID", "ses_child"},
           {"agent", "general"},
           {"description", "work"}},
  };
  for (const Json &value : values) {
    const auto decoded = decode<OutstandingItem>(value);
    REQUIRE(decoded.hasValue());
    const Json encoded = encode(decoded.value());
    CHECK(encoded == value);
    CHECK(encoded["kind"] == value["kind"]);
  }

  const auto shell = decode<OutstandingItem>(values[0]);
  REQUIRE(shell.hasValue());
  CHECK(std::holds_alternative<Shell>(shell.value()));
  CHECK(shell_persistent::isMarked(encode(shell.value())));

  const auto image = decode<OutstandingItem>(values[1]);
  REQUIRE(image.hasValue());
  CHECK(std::holds_alternative<Image>(image.value()));

  const auto video = decode<OutstandingItem>(values[2]);
  REQUIRE(video.hasValue());
  CHECK(std::holds_alternative<Video>(video.value()));

  const auto codemode = decode<OutstandingItem>(values[3]);
  REQUIRE(codemode.hasValue());
  CHECK(std::holds_alternative<CodeMode>(codemode.value()));

  const auto subagent = decode<OutstandingItem>(values[4]);
  REQUIRE(subagent.hasValue());
  REQUIRE(std::holds_alternative<Subagent>(subagent.value()));
  CHECK(std::get<Subagent>(subagent.value()).sessionID == "ses_outstanding");
  CHECK(std::get<Subagent>(subagent.value()).childSessionID == "ses_child");
}

TEST_CASE("video recovery carries its ID and optional target context", "[job-recovery]") {
  const Json value = {
      {"kind", "video"},
      {"sessionID", "ses_video"},
      {"path", "video.mp4"},
      {"videoID", "video_0123456789abABCDEFGHIJKLMN"},
      {"target",
       {{"base", {{"absolute", "/work"}, {"environment", {{"id", "local"}}}}},
        {"cwd", {{"absolute", "/work/sub"}, {"environment", {{"id", "local"}}}}},
        {"agent", "general"},
        {"messageID", "msg_call"},
        {"callID", "call_1"},
        {"authorizedExternal", Json::array({"local:/tmp", "gpu:/data"})}}},
  };
  const auto decoded = decode<Recovery>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(std::holds_alternative<VideoRecovery>(decoded.value()));
  const VideoRecovery &video = std::get<VideoRecovery>(decoded.value());
  CHECK(video.videoID == "video_0123456789abABCDEFGHIJKLMN");
  REQUIRE(video.target.has_value());
  CHECK(video.target->base.absolute == "/work");
  CHECK(video.target->base.environment.id == "local");
  REQUIRE(video.target->cwd.has_value());
  CHECK(video.target->cwd->absolute == "/work/sub");
  CHECK(video.target->agent == std::optional<std::string>("general"));
  CHECK(video.target->messageID == "msg_call");
  CHECK(video.target->callID == "call_1");
  CHECK(video.target->authorizedExternal == std::vector<std::string>{"local:/tmp", "gpu:/data"});
  CHECK(encode(decoded.value()) == value);

  const Json minimal = {{"kind", "video"},
                        {"sessionID", "ses_video"},
                        {"path", "video.mp4"},
                        {"videoID", "video_0123456789abABCDEFGHIJKLMN"}};
  const auto minimalDecoded = decode<Recovery>(minimal);
  REQUIRE(minimalDecoded.hasValue());
  REQUIRE(std::holds_alternative<VideoRecovery>(minimalDecoded.value()));
  CHECK_FALSE(std::get<VideoRecovery>(minimalDecoded.value()).target.has_value());
  const Json encodedMinimal = encode(minimalDecoded.value());
  CHECK(encodedMinimal == minimal);
  CHECK_FALSE(encodedMinimal.contains("target"));

  const Json targetWithoutOptionals = {
      {"kind", "video"},
      {"sessionID", "ses_video"},
      {"path", "video.mp4"},
      {"videoID", "video_0123456789abABCDEFGHIJKLMN"},
      {"target",
       {{"base", {{"absolute", "/work"}, {"environment", {{"id", "local"}}}}},
        {"messageID", "msg_call"},
        {"callID", "call_1"},
        {"authorizedExternal", Json::array()}}},
  };
  const auto targetDecoded = decode<Recovery>(targetWithoutOptionals);
  REQUIRE(targetDecoded.hasValue());
  REQUIRE(std::holds_alternative<VideoRecovery>(targetDecoded.value()));
  const auto &target = std::get<VideoRecovery>(targetDecoded.value()).target;
  REQUIRE(target.has_value());
  CHECK_FALSE(target->cwd.has_value());
  CHECK_FALSE(target->agent.has_value());
  const Json encodedTarget = encode(targetDecoded.value());
  CHECK(encodedTarget == targetWithoutOptionals);
  CHECK_FALSE(encodedTarget["target"].contains("cwd"));
  CHECK_FALSE(encodedTarget["target"].contains("agent"));

  Json badVideoID = minimal;
  badVideoID["videoID"] = "video_zzzzzzzzzzzzABCDEFGHIJKLMN";
  CHECK_FALSE(decode<Recovery>(badVideoID).hasValue());

  Json badMessageID = targetWithoutOptionals;
  badMessageID["target"]["messageID"] = "evt_not_a_message";
  CHECK_FALSE(decode<Recovery>(badMessageID).hasValue());

  Json missingAuthorized = targetWithoutOptionals;
  missingAuthorized["target"].erase("authorizedExternal");
  CHECK_FALSE(decode<Recovery>(missingAuthorized).hasValue());

  Json nullCwd = targetWithoutOptionals;
  nullCwd["target"]["cwd"] = nullptr;
  CHECK_FALSE(decode<Recovery>(nullCwd).hasValue());
}

TEST_CASE("subagent recovery retains parent, outstanding items and report cursor", "[job-recovery]") {
  const Json outstandingShell = {{"kind", "shell"},
                                 {"sessionID", "ses_parent"},
                                 {"shellID", "sh_held"},
                                 {"command", "serve"},
                                 {"persistent", true}};
  const Json outstandingImage = {{"kind", "image"},
                                 {"sessionID", "ses_parent"},
                                 {"path", "chart.png"},
                                 {"model", "openai/gpt-image-1"}};
  const Json value = {
      {"kind", "subagent"},
      {"childSessionID", "ses_child"},
      {"agent", "general"},
      {"description", "held work"},
      {"parentSessionID", "ses_parent"},
      {"outstanding", Json::array({outstandingShell, outstandingImage})},
      {"afterSeq", 42},
  };
  const auto decoded = decode<Recovery>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(std::holds_alternative<SubagentRecovery>(decoded.value()));
  const SubagentRecovery &subagent = std::get<SubagentRecovery>(decoded.value());
  CHECK(subagent.childSessionID == "ses_child");
  CHECK(subagent.agent == "general");
  CHECK(subagent.description == "held work");
  CHECK(subagent.parentSessionID == "ses_parent");
  REQUIRE(subagent.outstanding.has_value());
  REQUIRE(subagent.outstanding->size() == 2);
  CHECK(std::holds_alternative<Shell>((*subagent.outstanding)[0]));
  CHECK(std::holds_alternative<Image>((*subagent.outstanding)[1]));
  CHECK(subagent.afterSeq == std::optional<double>(42));
  const Json encoded = encode(decoded.value());
  CHECK(encoded == value);

  const Json minimal = {{"kind", "subagent"},
                        {"childSessionID", "ses_child"},
                        {"agent", "general"},
                        {"description", "held work"},
                        {"parentSessionID", "ses_parent"}};
  const auto minimalDecoded = decode<Recovery>(minimal);
  REQUIRE(minimalDecoded.hasValue());
  REQUIRE(std::holds_alternative<SubagentRecovery>(minimalDecoded.value()));
  const auto &minimalSubagent = std::get<SubagentRecovery>(minimalDecoded.value());
  CHECK_FALSE(minimalSubagent.outstanding.has_value());
  CHECK_FALSE(minimalSubagent.afterSeq.has_value());
  const Json encodedMinimal = encode(minimalDecoded.value());
  CHECK(encodedMinimal == minimal);
  CHECK_FALSE(encodedMinimal.contains("outstanding"));
  CHECK_FALSE(encodedMinimal.contains("afterSeq"));

  Json invalidNested = value;
  invalidNested["outstanding"][0]["sessionID"] = "not_a_session";
  CHECK_FALSE(decode<Recovery>(invalidNested).hasValue());

  Json nullOutstanding = minimal;
  nullOutstanding["outstanding"] = nullptr;
  CHECK_FALSE(decode<Recovery>(nullOutstanding).hasValue());
}

TEST_CASE("recovery rejects unknown kinds and malformed session identifiers", "[job-recovery]") {
  CHECK_FALSE(decode<Recovery>(Json{{"kind", "bogus"}}).hasValue());
  CHECK_FALSE(decode<OutstandingItem>(Json{{"kind", "bogus"}}).hasValue());
  CHECK_FALSE(decode<Recovery>(Json::array()).hasValue());

  const std::vector<Json> invalidSessions = {
      Json{{"kind", "codemode"}, {"sessionID", "bad"}, {"jobID", "sh_job"}},
      Json{{"kind", "shell"}, {"sessionID", "bad"}, {"shellID", "sh_1"}, {"command", "serve"}},
      Json{{"kind", "image"}, {"sessionID", "bad"}, {"path", "a.png"}, {"model", "m"}},
      Json{{"kind", "video"}, {"sessionID", "bad"}, {"path", "a.mp4"}},
      Json{{"kind", "subagent"},
           {"sessionID", "bad"},
           {"childSessionID", "ses_child"},
           {"agent", "general"},
           {"description", "work"}},
  };
  for (const Json &value : invalidSessions) {
    CHECK_FALSE(decode<OutstandingItem>(value).hasValue());
    CHECK_FALSE(decode<Recovery>(value).hasValue());
  }

  const Json badChild = {{"kind", "subagent"},
                         {"childSessionID", "bad"},
                         {"agent", "general"},
                         {"description", "held work"},
                         {"parentSessionID", "ses_parent"}};
  CHECK_FALSE(decode<OutstandingItem>(badChild).hasValue());
  CHECK_FALSE(decode<Recovery>(badChild).hasValue());

  Json badParent = badChild;
  badParent["childSessionID"] = "ses_child";
  badParent["parentSessionID"] = "bad";
  CHECK_FALSE(decode<Recovery>(badParent).hasValue());

  Json nullPersistent = {{"kind", "shell"},
                         {"sessionID", "ses_ok"},
                         {"shellID", "sh_1"},
                         {"command", "serve"},
                         {"persistent", nullptr}};
  CHECK_FALSE(decode<OutstandingItem>(nullPersistent).hasValue());
  CHECK_FALSE(decode<Recovery>(nullPersistent).hasValue());
}
