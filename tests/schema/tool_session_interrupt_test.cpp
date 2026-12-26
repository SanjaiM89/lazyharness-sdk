#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/session_errors.hpp"
#include "schema/tool_session_interrupt.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::tool_session_interrupt;

namespace {

using GetResult = lazycode::Result<SessionRecord, session_errors::NotFoundError>;

struct Harness {
  std::map<std::string, std::optional<std::string>> parents;
  std::map<std::string, std::vector<std::string>> children;
  std::vector<std::string> events;
  std::vector<session_errors::NotFoundError> missingGets;

  Sessions sessions() {
    return Sessions{
        .get =
            [this](const std::string &sessionID) -> GetResult {
              events.push_back("get:" + sessionID);
              const auto found = parents.find(sessionID);
              if (found == parents.end()) {
                session_errors::NotFoundError error{.sessionID = sessionID};
                missingGets.push_back(error);
                return GetResult::err(error);
              }
              return GetResult::ok(SessionRecord{.parentID = found->second});
            },
        .interrupt =
            [this](const std::string &sessionID) { events.push_back("interrupt:" + sessionID); },
        .list =
            [this](const std::string &parentID, int limit) {
              events.push_back("list:" + parentID + ":" + std::to_string(limit));
              const auto found = children.find(parentID);
              if (found == children.end()) return ListResult{};
              ListResult result;
              for (const std::string &child : found->second) {
                result.data.push_back(ListedSession{.id = child});
              }
              return result;
            },
    };
  }

  Jobs jobs() {
    return Jobs{.cancelSession =
                    [this](const std::string &sessionID) { events.push_back("cancel:" + sessionID); }};
  }
};

}  // namespace

TEST_CASE("interrupt tool exposes its metadata, schema and input codec", "[tool-session-interrupt]") {
  CHECK(pluginID == "opencode.tool.session-interrupt");
  CHECK(name == "interrupt");
  CHECK(toolNamespace == "opencode.session");
  CHECK(codemode);
  CHECK(description() == "Interrupt a session, and stop its background commands and subagents too.");

  CHECK(inputSchema() ==
        Json{{"type", "object"},
             {"properties",
              {{"sessionID",
                {{"type", "string"}, {"description", "The session to interrupt."}}}}},
             {"required", {"sessionID"}},
             {"additionalProperties", false}});

  const Input input{.sessionID = "ses_target"};
  CHECK(encodeValue(input) == Json{{"sessionID", "ses_target"}});
  CHECK(decode<Input>(Json{{"sessionID", "ses_target"}}).value() == input);

  CHECK_FALSE(decode<Input>(Json::object()).hasValue());
  CHECK_FALSE(decode<Input>(Json{{"sessionID", 42}}).hasValue());
  CHECK_FALSE(decode<Input>(Json{{"sessionID", "target"}}).hasValue());
  CHECK_FALSE(decode<Input>(Json{{"sessionID", ""}}).hasValue());
}

TEST_CASE("interrupt tool stops the target session tree recursively", "[tool-session-interrupt]") {
  Harness harness;
  harness.parents = {
      {"ses_target", std::nullopt},
      {"ses_caller", std::string("ses_root")},
      {"ses_root", std::nullopt},
      {"ses_child", std::string("ses_target")},
      {"ses_grandchild", std::string("ses_child")},
  };
  harness.children = {
      {"ses_target", {"ses_child", "ses_leaf"}},
      {"ses_child", {"ses_grandchild"}},
  };

  const auto result = execute(Input{.sessionID = "ses_target"}, Context{.sessionID = "ses_caller"},
                              harness.sessions(), harness.jobs());
  REQUIRE(result.hasValue());
  CHECK(result.value() == "Interrupted session ses_target.");
  CHECK(harness.events ==
        std::vector<std::string>{
            "get:ses_target", "get:ses_caller", "get:ses_root",
            "cancel:ses_target", "interrupt:ses_target", "cancel:ses_target", "list:ses_target:1000",
            "cancel:ses_child", "interrupt:ses_child", "cancel:ses_child", "list:ses_child:1000",
            "cancel:ses_grandchild", "interrupt:ses_grandchild", "cancel:ses_grandchild",
            "list:ses_grandchild:1000",
            "cancel:ses_leaf", "interrupt:ses_leaf", "cancel:ses_leaf", "list:ses_leaf:1000",
        });
}

TEST_CASE("interrupt tool refuses to interrupt the caller or a session above it", "[tool-session-interrupt]") {
  {
    Harness harness;
    harness.parents = {{"ses_target", std::nullopt}};
    const auto result = execute(Input{.sessionID = "ses_target"}, Context{.sessionID = "ses_target"},
                                harness.sessions(), harness.jobs());
    REQUIRE_FALSE(result.hasValue());
    CHECK(result.error() == tool::Error{.message = "A session can't interrupt itself or a session above it"});
    CHECK(harness.events == std::vector<std::string>{"get:ses_target"});
  }
  {
    Harness harness;
    harness.parents = {
        {"ses_target", std::nullopt},
        {"ses_caller", std::string("ses_target")},
    };
    const auto result = execute(Input{.sessionID = "ses_target"}, Context{.sessionID = "ses_caller"},
                                harness.sessions(), harness.jobs());
    REQUIRE_FALSE(result.hasValue());
    CHECK(result.error() == tool::Error{.message = "A session can't interrupt itself or a session above it"});
    CHECK(harness.events == std::vector<std::string>{"get:ses_target", "get:ses_caller"});
  }
}

TEST_CASE("interrupt tool wraps session lookup errors as ToolFailure", "[tool-session-interrupt]") {
  {
    Harness harness;
    const auto result = execute(Input{.sessionID = "ses_missing"}, Context{.sessionID = "ses_caller"},
                                harness.sessions(), harness.jobs());
    REQUIRE_FALSE(result.hasValue());
    const session_errors::NotFoundError error{.sessionID = "ses_missing"};
    CHECK(result.error() == tool::Error{.message = "Unable to interrupt session ses_missing",
                                        .error = encodeValue(error)});
    CHECK(harness.events == std::vector<std::string>{"get:ses_missing"});
  }
  {
    Harness harness;
    harness.parents = {{"ses_target", std::nullopt}};
    const auto result = execute(Input{.sessionID = "ses_target"}, Context{.sessionID = "ses_caller"},
                                harness.sessions(), harness.jobs());
    REQUIRE_FALSE(result.hasValue());
    const session_errors::NotFoundError error{.sessionID = "ses_caller"};
    CHECK(result.error() == tool::Error{.message = "Unable to interrupt session ses_target",
                                        .error = encodeValue(error)});
    CHECK(harness.events == std::vector<std::string>{"get:ses_target", "get:ses_caller"});
  }
}
