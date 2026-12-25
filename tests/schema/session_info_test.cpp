#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/session_info.hpp"

using lazycode::schema::Json;
using lazycode::schema::session_info::ModelRow;
using lazycode::schema::session_info::Row;
using lazycode::schema::session_info::fromRow;

namespace {

Row minimalRow() {
  Row row;
  row.id = "ses_1";
  row.project_id = "prj_1";
  row.directory = "/work/project";
  return row;
}

}  // namespace

TEST_CASE("session info fromRow maps every stored field", "[session-info]") {
  Row row = minimalRow();
  row.workspace_id = "wrk_1";
  row.parent_id = "ses_parent";
  row.fork_session_id = "ses_origin";
  row.fork_boundary = lazycode::schema::session_fork::Before{"msg_boundary"};
  row.path = "src";
  row.title = "Session title";
  row.metadata = lazycode::schema::session_metadata::SessionMetadata{
      {"$opencode_experimental_cwd",
       Json{{"absolute", "/work/other"}, {"environment", Json{{"id", "local"}}}}},
      {"owner", "host"},
  };
  row.cost = 1.25;
  row.tokens_input = 100;
  row.tokens_output = 200;
  row.tokens_reasoning = 50;
  row.tokens_cache_read = 10;
  row.tokens_cache_write = 20;
  row.revert = Json{{"messageID", "msg_revert"}, {"snapshot", "snap_1"}};
  row.permission = lazycode::schema::permission::Ruleset{
      lazycode::schema::permission::Rule{"edit", "src/**", lazycode::schema::permission::Effect::allow},
  };
  row.agent = "build";
  row.model = ModelRow{"model-1", "provider-1", std::nullopt};
  row.time_created = 1000;
  row.time_updated = 2000;
  row.time_busy = 1500;
  row.time_idle = 1800;
  row.time_viewed = 1900;
  row.time_archived = 1950;
  row.idle_outcome = lazycode::schema::session::Outcome::succeeded;

  const lazycode::schema::session::Info info = fromRow(row);
  REQUIRE(info.id == "ses_1");
  REQUIRE(info.projectID == "prj_1");
  REQUIRE(info.title == std::optional<std::string>("Session title"));
  REQUIRE(info.parentID == std::optional<std::string>("ses_parent"));
  REQUIRE(info.fork.has_value());
  REQUIRE(info.fork->sessionID == "ses_origin");
  REQUIRE(info.fork->boundary ==
          lazycode::schema::session_fork::Boundary{lazycode::schema::session_fork::Before{"msg_boundary"}});
  REQUIRE(info.agent == std::optional<std::string>("build"));
  REQUIRE(info.model ==
          std::optional<lazycode::schema::model::Ref>(
              lazycode::schema::model::Ref{"model-1", "provider-1", "default"}));
  REQUIRE(info.cost == 1.25);
  REQUIRE(info.tokens == lazycode::schema::token_usage::Info{100, 200, 50, {10, 20}});
  REQUIRE(info.location ==
          lazycode::schema::location::Ref{"/work/project", std::optional<std::string>("wrk_1")});
  REQUIRE(info.subpath == std::optional<std::string>("src"));
  REQUIRE(info.metadata ==
          std::optional<lazycode::schema::session_metadata::SessionMetadata>(
              lazycode::schema::session_metadata::SessionMetadata{{"owner", "host"}}));
  REQUIRE(info.permissions.has_value());
  REQUIRE(*info.permissions == *row.permission);
  REQUIRE(info.revert.has_value());
  REQUIRE(info.revert->messageID == "msg_revert");
  REQUIRE(info.revert->snapshot == std::optional<std::string>("snap_1"));
  REQUIRE(info.outcome == std::optional<lazycode::schema::session::Outcome>(
                              lazycode::schema::session::Outcome::succeeded));
  REQUIRE(info.time.created == 1000);
  REQUIRE(info.time.updated == 2000);
  REQUIRE(info.time.busy == std::optional<double>(1500));
  REQUIRE(info.time.idle == std::optional<double>(1800));
  REQUIRE(info.time.viewed == std::optional<double>(1900));
  REQUIRE(info.time.archived == std::optional<double>(1950));
}

TEST_CASE("session info fromRow keeps absent and falsy stored fields undefined", "[session-info]") {
  const Row row = minimalRow();
  const lazycode::schema::session::Info info = fromRow(row);
  REQUIRE_FALSE(info.title.has_value());
  REQUIRE_FALSE(info.parentID.has_value());
  REQUIRE_FALSE(info.fork.has_value());
  REQUIRE_FALSE(info.agent.has_value());
  REQUIRE_FALSE(info.model.has_value());
  REQUIRE(info.cost == 0);
  REQUIRE(info.tokens == lazycode::schema::token_usage::Info{});
  REQUIRE(info.location == lazycode::schema::location::Ref{"/work/project", std::nullopt});
  REQUIRE_FALSE(info.subpath.has_value());
  REQUIRE_FALSE(info.metadata.has_value());
  REQUIRE_FALSE(info.permissions.has_value());
  REQUIRE_FALSE(info.revert.has_value());
  REQUIRE_FALSE(info.outcome.has_value());
  REQUIRE(info.time.created == 0);
  REQUIRE(info.time.updated == 0);
  REQUIRE_FALSE(info.time.busy.has_value());
  REQUIRE_FALSE(info.time.idle.has_value());
  REQUIRE_FALSE(info.time.viewed.has_value());
  REQUIRE_FALSE(info.time.archived.has_value());

  // Empty strings survive for plain optional columns, but falsy path/fork fields are omitted.
  Row falsy = minimalRow();
  falsy.title = "";
  falsy.agent = "";
  falsy.path = "";
  falsy.fork_session_id = "";
  falsy.fork_boundary = lazycode::schema::session_fork::Through{"msg_boundary"};
  const auto falsyInfo = fromRow(falsy);
  REQUIRE(falsyInfo.title == std::optional<std::string>(""));
  REQUIRE(falsyInfo.agent == std::optional<std::string>(""));
  REQUIRE_FALSE(falsyInfo.subpath.has_value());
  REQUIRE_FALSE(falsyInfo.fork.has_value());

  // A fork needs both parts.
  Row boundaryOnly = minimalRow();
  boundaryOnly.fork_boundary = lazycode::schema::session_fork::Before{"msg_boundary"};
  REQUIRE_FALSE(fromRow(boundaryOnly).fork.has_value());
  Row sessionOnly = minimalRow();
  sessionOnly.fork_session_id = "ses_origin";
  REQUIRE_FALSE(fromRow(sessionOnly).fork.has_value());

  // Metadata is stripped through SessionCwdStore storage rules.
  Row cwdOnly = minimalRow();
  cwdOnly.metadata = lazycode::schema::session_metadata::SessionMetadata{
      {"$opencode_experimental_cwd",
       Json{{"absolute", "/only"}, {"environment", Json{{"id", "local"}}}}},
  };
  REQUIRE_FALSE(fromRow(cwdOnly).metadata.has_value());
  Row emptyMetadata = minimalRow();
  emptyMetadata.metadata = lazycode::schema::session_metadata::SessionMetadata{};
  REQUIRE(fromRow(emptyMetadata).metadata ==
          std::optional<lazycode::schema::session_metadata::SessionMetadata>(
              lazycode::schema::session_metadata::SessionMetadata{}));

  // Model variants pass through when present, and default only when absent.
  Row variantModel = minimalRow();
  variantModel.model = ModelRow{"model-1", "provider-1", "low"};
  REQUIRE(fromRow(variantModel).model->variant == std::optional<std::string>("low"));
  Row emptyVariant = minimalRow();
  emptyVariant.model = ModelRow{"model-1", "provider-1", ""};
  REQUIRE(fromRow(emptyVariant).model->variant == std::optional<std::string>(""));
}

TEST_CASE("session info fromRow normalizes legacy persisted revert state", "[session-info]") {
  Row row = minimalRow();
  row.revert = Json{
      {"messageID", "msg_legacy"},
      {"snapshot", "snap_legacy"},
      {"files", Json::array({Json{{"path", "a.ts"},
                                  {"status", "added"},
                                  {"additions", 3},
                                  {"deletions", 1},
                                  {"patch", "@@ -0,0 +1 @@"}}})},
  };
  const auto info = fromRow(row);
  REQUIRE(info.revert.has_value());
  REQUIRE(info.revert->messageID == "msg_legacy");
  REQUIRE(info.revert->snapshot == std::optional<std::string>("snap_legacy"));
  REQUIRE(info.revert->files.has_value());
  REQUIRE(info.revert->files->size() == 1);
  REQUIRE(info.revert->files->at(0).file == "a.ts");
  REQUIRE(info.revert->files->at(0).status == lazycode::schema::file_diff::Status::added);
  REQUIRE(info.revert->files->at(0).additions == 3);
  REQUIRE(info.revert->files->at(0).deletions == 1);
  REQUIRE(info.revert->files->at(0).patch == "@@ -0,0 +1 @@");

  Row invalid = minimalRow();
  invalid.revert = Json{{"messageID", "msg_bad"}, {"files", Json::array({Json{{"path", "a.ts"}}})}};
  REQUIRE_THROWS_AS(fromRow(invalid), lazycode::schema::DecodeFailure);
}
