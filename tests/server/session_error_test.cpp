#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <string>

#include "server/handlers/session_error.hpp"

using namespace lazycode;
using namespace lazycode::server::session_error;

TEST_CASE("yieldable session errors preserve the handler failure policy", "[session-error]") {
  const std::string sessionID = "ses_test01";
  const protocol::SessionNotFoundError error = missingSession(SessionNotFound{sessionID});

  REQUIRE(error.sessionID == sessionID);
  REQUIRE(error.message == "Session not found: " + sessionID);

  const protocol::SkillLoadError load = skillLoadFailed(SkillLoadFailedInput{"skill_a", "boom"});
  REQUIRE(load.skill == "skill_a");
  REQUIRE(load.message == "boom");

  const protocol::MessageNotFoundError message = missingMessage(MessageNotFound{sessionID, "msg_test01"});
  REQUIRE(message.sessionID == sessionID);
  REQUIRE(message.messageID == "msg_test01");
  REQUIRE(message.message == "Message not found: msg_test01");
}

TEST_CASE("message decode policy preserves its reference and log annotations", "[session-error]") {
  const std::string sessionID = "ses_test02";
  const std::string messageID = "msg_test02";
  const Failure failure = failedMessageDecode(MessageDecodeFailed{sessionID, messageID});

  REQUIRE(failure.error.message == "Unexpected server error. Check server logs for details.");
  REQUIRE(failure.error.ref.has_value());
  REQUIRE(std::regex_match(*failure.error.ref, std::regex("^err_[0-9a-f]{8}$")));

  REQUIRE(failure.log.message == schema::Json("failed to decode session message"));
  REQUIRE(failure.log.annotations ==
          schema::Json{{"ref", *failure.error.ref}, {"sessionID", sessionID}, {"messageID", messageID}});

  const auto snapshot = failedSnapshot("capture", sessionID);
  const Failure snapshotFailure = snapshot(schema::Json{{"message", "disk full"}});
  REQUIRE(snapshotFailure.error.message == "Unexpected server error. Check server logs for details.");
  REQUIRE(snapshotFailure.error.ref.has_value());
  REQUIRE(std::regex_match(*snapshotFailure.error.ref, std::regex("^err_[0-9a-f]{8}$")));
  REQUIRE(snapshotFailure.error.ref != failure.error.ref);
  REQUIRE(snapshotFailure.log.message == schema::Json("failed to capture"));
  REQUIRE(snapshotFailure.log.cause == schema::Json{{"message", "disk full"}});
  REQUIRE(snapshotFailure.log.annotations ==
          schema::Json{{"ref", *snapshotFailure.error.ref}, {"sessionID", sessionID}});
}
