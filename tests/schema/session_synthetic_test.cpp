#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/session_synthetic.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::session_synthetic;

namespace {

session::Info sessionInfo(const std::string &id, bool stagedRevert = false) {
  session::Info info;
  info.id = id;
  info.projectID = "proj_test";
  info.location = location::Ref{.directory = "/repo", .workspaceID = std::nullopt};
  if (stagedRevert) info.revert = session_revert::Revert{.messageID = "msg_revert"};
  return info;
}

session_inbox::Synthetic admittedSynthetic(const AdmitRequest &request) {
  session_inbox::Synthetic out;
  out.enqueued = session_inbox::Enqueued{
      .id = request.id,
      .sessionID = request.sessionID,
      .time = session_inbox::Enqueued::Time{.created = 1},
  };
  out.payload = request.item.payload;
  out.delivery = request.item.delivery;
  return out;
}

}  // namespace

TEST_CASE("session synthetic admits steer input with a fresh id and pokes an un-reverted session",
          "[session-synthetic]") {
  int getCalls = 0;
  int admitCalls = 0;
  std::vector<std::string> pokes;
  AdmitRequest observed;
  const Services services{
      .get =
          [&](const std::string &id) -> std::optional<session::Info> {
            ++getCalls;
            CHECK(id == "ses_test");
            return sessionInfo(id);
          },
      .admit =
          [&](const AdmitRequest &request) -> lazycode::Result<session_inbox::Info, AdmitError> {
            ++admitCalls;
            observed = request;
            return lazycode::Result<session_inbox::Info, AdmitError>::ok(admittedSynthetic(request));
          },
      .poke = [&](const std::string &id) { pokes.push_back(id); },
  };
  const Input input{
      .sessionID = "ses_test",
      .id = std::nullopt,
      .text = "Background completion",
      .description = "gist",
      .metadata = std::map<std::string, Json>{{"origin", "worker"}},
      .delivery = std::nullopt,
      .resume = std::nullopt,
  };

  const auto result = make(input, services);
  REQUIRE(result.hasValue());
  CHECK(getCalls == 2);
  CHECK(admitCalls == 1);
  CHECK(observed.id.rfind("msg_", 0) == 0);
  CHECK(observed.sessionID == "ses_test");
  CHECK(observed.wake == std::optional<bool>(true));
  CHECK(observed.item.delivery == session_inbox::Delivery::steer);
  CHECK(observed.item.payload.text == "Background completion");
  CHECK(observed.item.payload.description == std::optional<std::string>("gist"));
  REQUIRE(observed.item.payload.metadata.has_value());
  CHECK(observed.item.payload.metadata->at("origin") == "worker");
  CHECK(pokes == std::vector<std::string>{"ses_test"});
  const auto *admitted = std::get_if<session_inbox::Synthetic>(&result.value());
  REQUIRE(admitted != nullptr);
  CHECK(admitted->enqueued.id == observed.id);
}

TEST_CASE("session synthetic respects resume false and a staged revert", "[session-synthetic]") {
  int getCalls = 0;
  std::vector<std::string> pokes;
  AdmitRequest observed;
  const Services services{
      .get =
          [&](const std::string &id) -> std::optional<session::Info> {
            ++getCalls;
            return sessionInfo(id, true);
          },
      .admit =
          [&](const AdmitRequest &request) -> lazycode::Result<session_inbox::Info, AdmitError> {
            observed = request;
            return lazycode::Result<session_inbox::Info, AdmitError>::ok(admittedSynthetic(request));
          },
      .poke = [&](const std::string &id) { pokes.push_back(id); },
  };

  const auto resumed = make(
      Input{.sessionID = "ses_reverted",
            .id = std::string("msg_explicit"),
            .text = "Replay",
            .description = std::nullopt,
            .metadata = std::nullopt,
            .delivery = session_inbox::Delivery::queue,
            .resume = std::nullopt},
      services);
  REQUIRE(resumed.hasValue());
  CHECK(observed.id == "msg_explicit");
  CHECK(observed.wake == std::optional<bool>(true));
  CHECK(observed.item.delivery == session_inbox::Delivery::queue);
  CHECK(pokes.empty());
  CHECK(getCalls == 2);

  getCalls = 0;
  pokes.clear();
  observed = AdmitRequest{};
  const auto notResumed = make(
      Input{.sessionID = "ses_reverted",
            .id = std::string("msg_replay"),
            .text = "No wake",
            .description = std::nullopt,
            .metadata = std::nullopt,
            .delivery = std::nullopt,
            .resume = false},
      services);
  REQUIRE(notResumed.hasValue());
  CHECK(observed.id == "msg_replay");
  CHECK_FALSE(observed.wake.has_value());
  CHECK(pokes.empty());
  // The second lookup happens only for a resume.
  CHECK(getCalls == 1);
}

TEST_CASE("session synthetic reports missing sessions and maps inbox conflicts", "[session-synthetic]") {
  int admitCalls = 0;
  std::vector<std::string> pokes;
  const Input input{.sessionID = "ses_missing",
                    .id = std::string("msg_id"),
                    .text = "hi",
                    .description = std::nullopt,
                    .metadata = std::nullopt,
                    .delivery = std::nullopt,
                    .resume = std::nullopt};

  const auto missing = make(
      input,
      Services{
          .get = [](const std::string &) -> std::optional<session::Info> { return std::nullopt; },
          .admit =
              [&](const AdmitRequest &request) -> lazycode::Result<session_inbox::Info, AdmitError> {
                ++admitCalls;
                return lazycode::Result<session_inbox::Info, AdmitError>::ok(admittedSynthetic(request));
              },
          .poke = [&](const std::string &id) { pokes.push_back(id); },
      });
  REQUIRE_FALSE(missing.hasValue());
  const auto *notFound = std::get_if<session_errors::NotFoundError>(&missing.error());
  REQUIRE(notFound != nullptr);
  CHECK(notFound->sessionID == "ses_missing");
  CHECK(admitCalls == 0);

  const auto conflict = make(
      Input{.sessionID = "ses_conflict",
            .id = std::string("msg_conflict"),
            .text = "hi",
            .description = std::nullopt,
            .metadata = std::nullopt,
            .delivery = std::nullopt,
            .resume = std::nullopt},
      Services{
          .get = [](const std::string &id) -> std::optional<session::Info> { return sessionInfo(id); },
          .admit = [](const AdmitRequest &request) -> lazycode::Result<session_inbox::Info, AdmitError> {
            return lazycode::Result<session_inbox::Info, AdmitError>::err(LifecycleConflict{request.id});
          },
          .poke = [&](const std::string &id) { pokes.push_back(id); },
      });
  REQUIRE_FALSE(conflict.hasValue());
  const auto *syntheticConflict =
      std::get_if<session_errors::SyntheticConflictError>(&conflict.error());
  REQUIRE(syntheticConflict != nullptr);
  CHECK(syntheticConflict->sessionID == "ses_conflict");
  CHECK(syntheticConflict->inputID == "msg_conflict");
  CHECK(pokes.empty());

  // A mismatched admitted item also conflicts instead of poking.
  const auto mismatched = make(
      Input{.sessionID = "ses_conflict",
            .id = std::string("msg_wrong"),
            .text = "hi",
            .description = std::nullopt,
            .metadata = std::nullopt,
            .delivery = std::nullopt,
            .resume = std::nullopt},
      Services{
          .get = [](const std::string &id) -> std::optional<session::Info> { return sessionInfo(id); },
          .admit = [](const AdmitRequest &request) -> lazycode::Result<session_inbox::Info, AdmitError> {
            session_inbox::Compaction other;
            other.enqueued = session_inbox::Enqueued{
                .id = request.id,
                .sessionID = request.sessionID,
                .time = session_inbox::Enqueued::Time{.created = 1},
            };
            return lazycode::Result<session_inbox::Info, AdmitError>::ok(other);
          },
          .poke = [&](const std::string &id) { pokes.push_back(id); },
      });
  REQUIRE_FALSE(mismatched.hasValue());
  CHECK(std::holds_alternative<session_errors::SyntheticConflictError>(mismatched.error()));
  CHECK(pokes.empty());
}
