#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/interaction_settlement.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::interaction_settlement;

namespace {

form::Info info(const form::ID &id, const std::string &sessionID) {
  form::Info out;
  out.id = id;
  out.sessionID = sessionID;
  return out;
}

permission::Request request(const permission::ID &id, const std::string &sessionID) {
  permission::Request out;
  out.id = id;
  out.sessionID = sessionID;
  out.action = "bash";
  out.resources = {"ls"};
  return out;
}

}  // namespace

TEST_CASE("settles forms before permissions for the requested session") {
  std::vector<std::string> calls;
  std::vector<form::ID> cancelled;
  std::vector<Permission::ReplyInput> replies;
  std::vector<std::string> permissionSessionIDs;

  Input input{
      .sessionID = "ses_settle",
      .forms =
          Forms{
              .list =
                  [&](const std::string &sessionID) {
                    calls.push_back("forms.list:" + sessionID);
                    return lazycode::Result<std::vector<form::Info>, std::string>::ok(
                        {info("frm_a", sessionID), info("frm_b", sessionID)});
                  },
              .cancel =
                  [&](const form::ID &id) {
                    calls.push_back("forms.cancel:" + id);
                    cancelled.push_back(id);
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
      .permission =
          Permission{
              .forSession =
                  [&](const std::string &sessionID) {
                    calls.push_back("permission.forSession:" + sessionID);
                    permissionSessionIDs.push_back(sessionID);
                    return lazycode::Result<std::vector<permission::Request>, std::string>::ok(
                        {request("per_a", sessionID), request("per_b", sessionID)});
                  },
              .reply =
                  [&](const Permission::ReplyInput &reply) {
                    calls.push_back("permission.reply:" + reply.requestID);
                    replies.push_back(reply);
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
  };

  const auto settled = settle(input);
  REQUIRE(settled.hasValue());
  CHECK(cancelled == std::vector<form::ID>{"frm_a", "frm_b"});
  CHECK(permissionSessionIDs == std::vector<std::string>{"ses_settle"});
  CHECK(replies == std::vector<Permission::ReplyInput>{
                       Permission::ReplyInput{"per_a", permission::Reply::reject, std::nullopt},
                       Permission::ReplyInput{"per_b", permission::Reply::reject, std::nullopt},
                   });
  CHECK(calls == std::vector<std::string>{"forms.list:ses_settle", "forms.cancel:frm_a", "forms.cancel:frm_b",
                                          "permission.forSession:ses_settle", "permission.reply:per_a",
                                          "permission.reply:per_b"});
}

TEST_CASE("ignores individual cancel and reject failures and continues") {
  std::vector<form::ID> cancelled;
  std::vector<permission::ID> rejected;

  Input input{
      .sessionID = "ses_partial",
      .forms =
          Forms{
              .list =
                  [](const std::string &sessionID) {
                    return lazycode::Result<std::vector<form::Info>, std::string>::ok(
                        {info("frm_first", sessionID), info("frm_second", sessionID)});
                  },
              .cancel =
                  [&](const form::ID &id) {
                    cancelled.push_back(id);
                    if (id == "frm_first") return lazycode::Result<void, std::string>::err("already settled");
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
      .permission =
          Permission{
              .forSession =
                  [](const std::string &sessionID) {
                    return lazycode::Result<std::vector<permission::Request>, std::string>::ok(
                        {request("per_first", sessionID), request("per_second", sessionID)});
                  },
              .reply =
                  [&](const Permission::ReplyInput &reply) {
                    rejected.push_back(reply.requestID);
                    if (reply.requestID == "per_first") {
                      return lazycode::Result<void, std::string>::err("permission not found");
                    }
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
  };

  const auto settled = settle(input);
  REQUIRE(settled.hasValue());
  CHECK(cancelled == std::vector<form::ID>{"frm_first", "frm_second"});
  CHECK(rejected == std::vector<permission::ID>{"per_first", "per_second"});
}

TEST_CASE("returns form lookup failures before touching permissions") {
  bool permissionTouched = false;
  Input input{
      .sessionID = "ses_form_error",
      .forms =
          Forms{
              .list =
                  [](const std::string &) {
                    return lazycode::Result<std::vector<form::Info>, std::string>::err("form list failed");
                  },
              .cancel = [](const form::ID &) { return lazycode::Result<void, std::string>::ok(); },
          },
      .permission =
          Permission{
              .forSession =
                  [&](const std::string &) {
                    permissionTouched = true;
                    return lazycode::Result<std::vector<permission::Request>, std::string>::ok({});
                  },
              .reply = [](const Permission::ReplyInput &) { return lazycode::Result<void, std::string>::ok(); },
          },
  };

  const auto settled = settle(input);
  REQUIRE_FALSE(settled.hasValue());
  CHECK(settled.error() == "form list failed");
  CHECK_FALSE(permissionTouched);
}

TEST_CASE("returns permission lookup failures after settling forms") {
  std::vector<form::ID> cancelled;
  Input input{
      .sessionID = "ses_permission_error",
      .forms =
          Forms{
              .list =
                  [](const std::string &sessionID) {
                    return lazycode::Result<std::vector<form::Info>, std::string>::ok(
                        {info("frm_only", sessionID)});
                  },
              .cancel =
                  [&](const form::ID &id) {
                    cancelled.push_back(id);
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
      .permission =
          Permission{
              .forSession =
                  [](const std::string &) {
                    return lazycode::Result<std::vector<permission::Request>, std::string>::err(
                        "permission lookup failed");
                  },
              .reply = [](const Permission::ReplyInput &) { return lazycode::Result<void, std::string>::ok(); },
          },
  };

  const auto settled = settle(input);
  REQUIRE_FALSE(settled.hasValue());
  CHECK(settled.error() == "permission lookup failed");
  CHECK(cancelled == std::vector<form::ID>{"frm_only"});
}

TEST_CASE("skips absent and empty interaction caches") {
  CHECK(settle(Input{.sessionID = "ses_empty"}).hasValue());

  bool cancelCalled = false;
  bool replyCalled = false;
  Input input{
      .sessionID = "ses_none",
      .forms =
          Forms{
              .list = [](const std::string &) {
                return lazycode::Result<std::vector<form::Info>, std::string>::ok({});
              },
              .cancel =
                  [&](const form::ID &) {
                    cancelCalled = true;
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
      .permission =
          Permission{
              .forSession = [](const std::string &) {
                return lazycode::Result<std::vector<permission::Request>, std::string>::ok({});
              },
              .reply =
                  [&](const Permission::ReplyInput &) {
                    replyCalled = true;
                    return lazycode::Result<void, std::string>::ok();
                  },
          },
  };

  CHECK(settle(input).hasValue());
  CHECK_FALSE(cancelCalled);
  CHECK_FALSE(replyCalled);
}

TEST_CASE("rejects incomplete injected interaction callbacks") {
  const auto missingList = settle(Input{.sessionID = "ses_missing", .forms = Forms{}});
  REQUIRE_FALSE(missingList.hasValue());
  CHECK(missingList.error() == "forms callbacks are required");

  const auto missingPermission = settle(Input{.sessionID = "ses_missing", .permission = Permission{}});
  REQUIRE_FALSE(missingPermission.hasValue());
  CHECK(missingPermission.error() == "permission callbacks are required");
}
