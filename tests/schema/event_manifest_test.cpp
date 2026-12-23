#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>

#include "schema/agent.hpp"
#include "schema/config.hpp"
#include "schema/credential.hpp"
#include "schema/event_manifest.hpp"
#include "schema/filesystem.hpp"
#include "schema/filesystem_v1.hpp"
#include "schema/form.hpp"
#include "schema/integration.hpp"
#include "schema/mcp_event.hpp"
#include "schema/permission.hpp"
#include "schema/persistent_pty.hpp"
#include "schema/project.hpp"
#include "schema/reference.hpp"
#include "schema/session.hpp"
#include "schema/session_event.hpp"
#include "schema/workspace.hpp"
#include "schema/workspace_event.hpp"

using namespace lazycode::schema;
namespace manifest = lazycode::schema::event_manifest;

namespace {

bool contains(const std::vector<event::Definition> &definitions, const event::Definition &definition) {
  return std::find(definitions.begin(), definitions.end(), definition) != definitions.end();
}

std::vector<event::Definition> filtered(const std::vector<event::Definition> &definitions, const std::string &type) {
  std::vector<event::Definition> out;
  for (const auto &definition : definitions) {
    if (definition.type() == type) out.push_back(definition);
  }
  return out;
}

}  // namespace

TEST_CASE("owns the complete public event surface", "[event-manifest]") {
  REQUIRE(contains(manifest::ServerDefinitions(), agent::events::Updated()));
  REQUIRE(filtered(manifest::ServerDefinitions(), "agent.updated") ==
          std::vector<event::Definition>{agent::events::Updated()});
  REQUIRE(contains(manifest::Definitions(), agent::events::Updated()));
  REQUIRE(filtered(manifest::Definitions(), "agent.updated") == std::vector<event::Definition>{agent::events::Updated()});

  std::vector<std::string> latestKeys;
  for (const auto &[type, definition] : manifest::Latest()) latestKeys.push_back(type);
  std::vector<std::string> seen;
  std::set<std::string> seenSet;
  for (const auto &definition : manifest::Definitions()) {
    if (seenSet.insert(definition.type()).second) seen.push_back(definition.type());
  }
  // Latest is a std::map, so its keys are sorted; compare as sets with the
  // first-seen order deduplicated the same way.
  REQUIRE(latestKeys.size() == seen.size());
  REQUIRE(std::set<std::string>(latestKeys.begin(), latestKeys.end()) == seenSet);

  REQUIRE(manifest::Latest().at("agent.updated") == agent::events::Updated());
  REQUIRE(manifest::Server().at("mcp.status.changed") == mcp_event::events::StatusChanged());
  REQUIRE(manifest::Server().at("mcp.resources.changed") == mcp_event::events::ResourcesChanged());
  REQUIRE(manifest::Server().at("experimental.mcp.event") == mcp_event::events::ExperimentalEvent());
  REQUIRE_FALSE(manifest::isServer("experimental.mcp.subscription.changed"));
  REQUIRE(manifest::Server().at("session.created") == session_event::Created());
  REQUIRE(manifest::Server().at("session.deleted") == session_event::Deleted());
  REQUIRE(manifest::Server().at("project.updated") == project::events::Updated());
  REQUIRE_FALSE(manifest::isServer("mcp.tools.changed"));
  REQUIRE_FALSE(agent::events::Updated().isDurable());
  REQUIRE_FALSE(manifest::Durable().contains("agent.updated"));
}

TEST_CASE("uses canonical definitions for current public events", "[event-manifest]") {
  REQUIRE(&session::event::Created() == &session_event::Created());
  REQUIRE(session::event::Definitions() == session_event::Definitions());
  REQUIRE(&workspace::event::events::Ready() == &workspace_event::events::Ready());
  REQUIRE(workspace::event::events::Definitions() == workspace_event::events::Definitions());
  REQUIRE(manifest::Latest().at("session.step.ended") == session_event::step::Ended());
  REQUIRE(manifest::Latest().at("agent.updated") == agent::events::Updated());
  REQUIRE(manifest::Latest().at("project.updated") == project::events::Updated());
  REQUIRE(agent::events::Definitions() == std::vector<event::Definition>{agent::events::Updated()});
  REQUIRE(credential::events::Definitions() ==
          std::vector<event::Definition>{credential::events::Updated(), credential::events::Switched()});
  REQUIRE(project::events::Definitions() == std::vector<event::Definition>{project::events::Updated()});
  REQUIRE(config::events::Definitions() == std::vector<event::Definition>{config::events::Updated()});
  REQUIRE(filesystem::events::Definitions() == std::vector<event::Definition>{filesystem::events::Changed()});
  REQUIRE(filesystem_v1::events::Definitions() == std::vector<event::Definition>{filesystem_v1::events::Edited()});
  REQUIRE(integration::events::Definitions() == std::vector<event::Definition>{integration::events::Updated()});
  REQUIRE(permission::events::Definitions() ==
          std::vector<event::Definition>{permission::events::Asked(), permission::events::Replied()});
  REQUIRE(persistent_pty::events::Definitions() == std::vector<event::Definition>{persistent_pty::events::Added(),
                                                                                 persistent_pty::events::Removed(),
                                                                                 persistent_pty::events::Updated()});
  REQUIRE(form::events::Definitions() == std::vector<event::Definition>{form::events::Created(), form::events::Replied(),
                                                                        form::events::Cancelled()});
  REQUIRE(reference::events::Definitions() == std::vector<event::Definition>{reference::events::Updated()});
  REQUIRE(mcp_event::events::Definitions() ==
          std::vector<event::Definition>{mcp_event::events::ToolsChanged(), mcp_event::events::ResourcesChanged(),
                                         mcp_event::events::StatusChanged(), mcp_event::events::ExperimentalEvent(),
                                         mcp_event::events::ExperimentalSubscriptionChanged()});
  REQUIRE_FALSE(manifest::Latest().contains("mcp.browser.open.failed"));
  REQUIRE(manifest::Durable().at("session.step.ended.1") == session_event::step::Ended());
  REQUIRE_FALSE(manifest::Durable().contains("session.step.ended.2"));
}

TEST_CASE("keeps credential events public, canonical, and ephemeral", "[event-manifest]") {
  const Json data = {{"integrationID", "integration_test"}, {"credentialID", "cred_test"}};
  for (const auto &definition : credential::events::Definitions()) {
    REQUIRE(contains(manifest::ServerDefinitions(), definition));
    REQUIRE(contains(manifest::Definitions(), definition));
    REQUIRE(manifest::Server().at(definition.type()) == definition);
    REQUIRE(manifest::Latest().at(definition.type()) == definition);
    REQUIRE(definition.durability() == event::Durability::ephemeral);
    REQUIRE_FALSE(manifest::Durable().contains(definition.type()));
  }

  const auto updated = credential::events::Updated().decodeData(data);
  REQUIRE(updated.hasValue());
  REQUIRE(updated.value() == data);
  const auto switched = credential::events::Switched().decodeData(data);
  REQUIRE(switched.hasValue());
  REQUIRE(switched.value() == data);
  const Json switchedNull = {{"integrationID", "integration_test"}, {"credentialID", nullptr}};
  const auto switchedDecoded = credential::events::Switched().decodeData(switchedNull);
  REQUIRE(switchedDecoded.hasValue());
  REQUIRE(switchedDecoded.value() == switchedNull);

  REQUIRE_FALSE(manifest::isServer("credential.created"));
  REQUIRE_FALSE(manifest::isServer("credential.activated"));
  REQUIRE_FALSE(manifest::isServer("credential.deleted"));
  REQUIRE_FALSE(manifest::isServer("integration.connection.updated"));
  REQUIRE_FALSE(manifest::Latest().contains("integration.connection.updated"));
}

TEST_CASE("derives durable definitions from explicit definition durability", "[event-manifest]") {
  std::vector<std::string> keys;
  for (const auto &[key, definition] : manifest::Durable()) keys.push_back(key);
  std::sort(keys.begin(), keys.end());
  const std::vector<std::string> expected = {
      "session.agent.selected.1",        "session.archived.1",           "session.compaction.ended.1",
      "session.compaction.failed.1",     "session.compaction.started.1", "session.created.1",
      "session.deleted.2",               "session.execution.failed.1",   "session.execution.interrupted.1",
      "session.execution.started.1",     "session.execution.succeeded.1", "session.forked.2",
      "session.inbox.cancelled.1",       "session.inbox.delivered.1",    "session.inbox.delivery.changed.1",
      "session.inbox.enqueued.1",        "session.instructions.updated.2", "session.message.content.updated.1",
      "session.metadata.updated.1",      "session.model.selected.1",     "session.moved.1",
      "session.permissions.1",           "session.reasoning.ended.1",    "session.reasoning.started.1",
      "session.renamed.1",               "session.retry.scheduled.1",    "session.revert.cleared.1",
      "session.revert.committed.1",      "session.revert.staged.1",      "session.shell.ended.1",
      "session.shell.started.1",         "session.skill.activated.1",    "session.step.ended.1",
      "session.step.failed.1",           "session.step.first-token.1",   "session.step.started.1",
      "session.step.streamed.1",         "session.synthetic.1",          "session.text.ended.1",
      "session.text.started.1",          "session.tool.called.1",        "session.tool.durable.1",
      "session.tool.failed.2",           "session.tool.input.ended.1",   "session.tool.input.started.1",
      "session.tool.success.2",          "session.unarchived.1",         "session.usage.recorded.1",
      "session.viewed.1",                "worktree.resolved.1",
  };
  REQUIRE(keys == expected);

  std::vector<event::Definition> expectedDurable;
  for (const auto &definition : session_event::Definitions()) {
    if (definition.durability() == event::Durability::durable) expectedDurable.push_back(definition);
  }
  expectedDurable.push_back(session_event::UsageRecorded());
  expectedDurable.push_back(session_event::MessageContentUpdated());
  REQUIRE(session_event::DurableDefinitions() == expectedDurable);
  REQUIRE(session_event::UsageRecorded().isDurable());
  REQUIRE(manifest::Durable().at("session.usage.recorded.1") == session_event::UsageRecorded());
  REQUIRE_FALSE(contains(session_event::Definitions(), session_event::UsageRecorded()));
  REQUIRE_FALSE(contains(manifest::Definitions(), session_event::UsageRecorded()));
  REQUIRE_FALSE(contains(manifest::ServerDefinitions(), session_event::UsageRecorded()));
  REQUIRE_FALSE(manifest::Latest().contains("session.usage.recorded"));
  REQUIRE_FALSE(session_event::UsageUpdated().isDurable());
  REQUIRE_FALSE(session_event::compaction::Delta().isDurable());
  REQUIRE_FALSE(session_event::tool::Progress().isDurable());
  REQUIRE(manifest::Server().at("session.tool.progress") == session_event::tool::Progress());
  REQUIRE_FALSE(manifest::Durable().contains("session.compaction.delta.1"));
  REQUIRE(contains(manifest::ServerDefinitions(), session_event::UsageUpdated()));
  for (const auto &definition : manifest::Definitions()) REQUIRE_FALSE(definition.type().empty());
}

TEST_CASE("uses the current Session skill event as durable version 1", "[event-manifest]") {
  REQUIRE(manifest::Durable().at("session.skill.activated.1") == session_event::skill::Activated());
  REQUIRE(manifest::Latest().at("session.skill.activated") == session_event::skill::Activated());
}

TEST_CASE("keeps simplified session fragment and tool payloads on durable version 1", "[event-manifest]") {
  const auto text = session_event::text::Started().decodeData(
      {{"sessionID", "ses_test"}, {"assistantMessageID", "msg_test"}, {"ordinal", 0}});
  REQUIRE(text.hasValue());
  REQUIRE_FALSE(text.value().contains("textID"));
  const auto reasoning = session_event::reasoning::Ended().decodeData(
      {{"sessionID", "ses_test"},
       {"assistantMessageID", "msg_test"},
       {"ordinal", 0},
       {"text", "thought"},
       {"native", {{"signature", "sig"}}}});
  REQUIRE(reasoning.hasValue());
  REQUIRE_FALSE(reasoning.value().contains("reasoningID"));
  REQUIRE_FALSE(reasoning.value().contains("providerMetadata"));
  const auto tool = session_event::tool::Called().decodeData({{"sessionID", "ses_test"},
                                                              {"assistantMessageID", "msg_test"},
                                                              {"id", "call_test"},
                                                              {"input", Json::object()},
                                                              {"executed", true},
                                                              {"native", {{"itemId", "item_test"}}}});
  REQUIRE(tool.hasValue());
  REQUIRE_FALSE(tool.value().contains("tool"));
  REQUIRE_FALSE(tool.value().contains("provider"));
  REQUIRE(session_event::text::Started().durable()->version == 1);
  REQUIRE(session_event::tool::Called().durable()->version == 1);
}

TEST_CASE("keeps current session deletion minimal", "[event-manifest]") {
  const auto decoded = session_event::Deleted().decodeData(Json{{"sessionID", "ses_test"}});
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == Json({{"sessionID", "ses_test"}}));
  REQUIRE(session_event::Deleted().durable()->version == 2);
}
