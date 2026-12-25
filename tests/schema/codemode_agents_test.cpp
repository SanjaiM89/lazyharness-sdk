#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>

#include "../support/instructions_harness.hpp"
#include "schema/codemode_agents.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::schema::codemode_agents::CallError;
using lazycode::schema::codemode_agents::Metadata;
using lazycode::schema::codemode_agents::METADATA_KEY;
using lazycode::schema::codemode_agents::SessionMarker;
using lazycode::schema::codemode_agents::SessionRef;
using lazycode::test::instructions::Generation;
using lazycode::test::instructions::readInitial;
using lazycode::test::instructions::readUpdate;

Metadata markerMetadata(const std::string &id, Json marker) {
  marker["childID"] = id;
  return Metadata{{std::string(METADATA_KEY), std::move(marker)}};
}

}  // namespace

TEST_CASE("keys closed state strictly on durable closed: true rather than openWorkers membership",
          "[codemode-agents]") {
  const std::string id = "ses_worker_marker";
  const Metadata unclosed = markerMetadata(id, Json{{"structured", false}});
  const Metadata closed = markerMetadata(id, Json{{"structured", false}, {"closed", true}});

  const auto unclosedMarker = lazycode::schema::codemode_agents::sessionMarker(id, unclosed);
  REQUIRE(unclosedMarker.has_value());
  REQUIRE(*unclosedMarker == SessionMarker{id, std::nullopt, std::nullopt, false, std::nullopt, std::nullopt, std::nullopt});

  const auto closedMarker = lazycode::schema::codemode_agents::sessionMarker(id, closed);
  REQUIRE(closedMarker.has_value());
  REQUIRE(*closedMarker == SessionMarker{id, std::nullopt, std::nullopt, false, std::nullopt, std::nullopt, true});

  REQUIRE_FALSE(lazycode::schema::codemode_agents::isClosedWorker(id, unclosed));
  REQUIRE(lazycode::schema::codemode_agents::isClosedWorker(id, closed));
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isClosedWorker("ses_other", closed));

  // Holding a live handle does not close or unclose the durable state.
  lazycode::schema::codemode_agents::openWorker(id);
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isClosedWorker(id, unclosed));
  REQUIRE(lazycode::schema::codemode_agents::isClosedWorker(id, closed));
  lazycode::schema::codemode_agents::releaseWorker(id);

  REQUIRE_FALSE(lazycode::schema::codemode_agents::sessionMarker(id, std::nullopt).has_value());
  REQUIRE_FALSE(lazycode::schema::codemode_agents::sessionMarker(id, Metadata{}).has_value());
  REQUIRE_FALSE(lazycode::schema::codemode_agents::sessionMarker(id, Metadata{{std::string(METADATA_KEY), "x"}}).has_value());
  REQUIRE_FALSE(lazycode::schema::codemode_agents::sessionMarker(
                   id, markerMetadata(id, Json{{"structured", "no"}}))
                   .has_value());
  REQUIRE_FALSE(lazycode::schema::codemode_agents::sessionMarker(
                   "ses_other", markerMetadata(id, Json{{"structured", false}}))
                   .has_value());
}

TEST_CASE("tells a durable agent() child from an agent.start() worker, defaulting older markers to a worker",
          "[codemode-agents]") {
  const std::string id = "ses_child_kind";
  const auto metadata = [&id](Json marker) { return std::optional<Metadata>(markerMetadata(id, std::move(marker))); };

  const auto agent = lazycode::schema::codemode_agents::sessionMarker(
      id, metadata(Json{{"structured", false}, {"kind", "agent"}, {"runID", "cm_run"}}));
  REQUIRE(agent.has_value());
  REQUIRE(agent->kind == std::optional<std::string>("agent"));
  REQUIRE(agent->runID == std::optional<std::string>("cm_run"));
  REQUIRE_FALSE(agent->structured);

  const auto worker = lazycode::schema::codemode_agents::sessionMarker(
      id, metadata(Json{{"structured", false}, {"kind", "worker"}}));
  REQUIRE(worker.has_value());
  REQUIRE(worker->kind == std::optional<std::string>("worker"));
  REQUIRE_FALSE(worker->runID.has_value());

  // Markers written before durable agent() have no kind and must keep behaving as workers.
  const auto legacy = lazycode::schema::codemode_agents::sessionMarker(
      id, metadata(Json{{"structured", false}}));
  REQUIRE(legacy.has_value());
  REQUIRE_FALSE(legacy->kind.has_value());

  const auto unknown = lazycode::schema::codemode_agents::sessionMarker(
      id, metadata(Json{{"structured", false}, {"kind", "other"}}));
  REQUIRE(unknown.has_value());
  REQUIRE_FALSE(unknown->kind.has_value());

  const auto extra = lazycode::schema::codemode_agents::sessionMarker(
      id,
      metadata(Json{{"structured", true},
                    {"runID", 7},
                    {"schema", Json{{"type", "object"}}},
                    {"wrapped", true},
                    {"closed", "yes"}}));
  REQUIRE(extra.has_value());
  REQUIRE(extra->structured);
  REQUIRE_FALSE(extra->runID.has_value());
  REQUIRE(extra->schema == std::optional<Json>(Json{{"type", "object"}}));
  REQUIRE(extra->wrapped == std::optional<bool>(true));
  REQUIRE_FALSE(extra->closed.has_value());
}

TEST_CASE("reads a worker from its persisted marker and parent, not this process's open handles",
          "[codemode-agents]") {
  const std::string id = "ses_worker_persisted";
  const Metadata metadata = markerMetadata(id, Json{{"structured", false}});

  REQUIRE(lazycode::schema::codemode_agents::isWorkerSession(SessionRef{id, "ses_parent", metadata}));
  // A durable agent() child is an ordinary session: its own scripts deliver their notices after a restart.
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isWorkerSession(
      SessionRef{id, "ses_parent",
                 markerMetadata(id, Json{{"structured", false}, {"kind", "agent"}})}));
  // A root session is not a worker even if it inherited a marker-shaped entry.
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isWorkerSession(SessionRef{id, std::nullopt, metadata}));
  // Only the child's own marker counts.
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isWorkerSession(SessionRef{"ses_other", "ses_parent", metadata}));
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isOpenWorker(id));
  REQUIRE_FALSE(lazycode::schema::codemode_agents::isWorkerSession(SessionRef{"ses_plain", "ses_parent", std::nullopt}));
}

TEST_CASE("hides agent() and agent.start() when subagent spawning is denied", "[codemode-agents]") {
  const Generation full = readInitial(lazycode::schema::codemode_agents::instructions(true, true));
  const Generation llmOnly = readInitial(lazycode::schema::codemode_agents::instructions(true, false));
  REQUIRE(full.text == std::string(lazycode::schema::codemode_agents::guide()));
  REQUIRE(full.text.find("agent.start(") != std::string::npos);
  REQUIRE(full.text.find("A worker belongs to the script that started it") != std::string::npos);
  REQUIRE(llmOnly.text == std::string(lazycode::schema::codemode_agents::llmOnlyGuide()));
  REQUIRE(llmOnly.text.find("llm(") != std::string::npos);
  REQUIRE(llmOnly.text.find("agent.start(") == std::string::npos);
  REQUIRE(llmOnly.text.find("await agent(") == std::string::npos);

  // Losing subagent spawning sends the transition note before the llm-only guide.
  const Generation downgraded = readUpdate(lazycode::schema::codemode_agents::instructions(true, false), full);
  REQUIRE(downgraded.text ==
          "agent() and agent.start() are no longer available in Code Mode scripts; llm() still is.\n\n" +
              std::string(lazycode::schema::codemode_agents::llmOnlyGuide()));

  // Disabling Code Mode withdraws the source; initializing disabled emits nothing.
  const Generation removed = readUpdate(lazycode::schema::codemode_agents::instructions(false), llmOnly);
  REQUIRE(removed.text == "agent(), agent.start() and llm() are no longer available in Code Mode scripts.");
  REQUIRE(removed.values.empty());
  REQUIRE(readInitial(lazycode::schema::codemode_agents::instructions(false)).text.empty());
}

TEST_CASE("codemode agents metadata, registries and display", "[codemode-agents]") {
  const std::string id = "ses_child_closed";
  const Metadata original = {{"other", 1}};
  const Metadata closed = lazycode::schema::codemode_agents::closedMetadata(id, original);
  REQUIRE(closed.at("other") == 1);
  REQUIRE(closed.at(std::string(METADATA_KEY)) ==
          Json{{"childID", id}, {"structured", false}, {"closed", true}});
  REQUIRE(original.find(std::string(METADATA_KEY)) == original.end());

  const Metadata emptyClosed = lazycode::schema::codemode_agents::closedMetadata(id, std::nullopt);
  REQUIRE(emptyClosed.size() == 1);
  REQUIRE(lazycode::schema::codemode_agents::isClosedWorker(id, emptyClosed));

  using lazycode::schema::codemode_agents::isOpenWorker;
  using lazycode::schema::codemode_agents::isStopping;
  using lazycode::schema::codemode_agents::markStopping;
  using lazycode::schema::codemode_agents::openWorker;
  using lazycode::schema::codemode_agents::openWorkerIDs;
  using lazycode::schema::codemode_agents::releaseWorker;
  using lazycode::schema::codemode_agents::unmarkStopping;

  const std::string worker = "ses_registry_worker";
  REQUIRE_FALSE(isOpenWorker(worker));
  openWorker(worker);
  REQUIRE(isOpenWorker(worker));
  const std::set<std::string> snapshot = openWorkerIDs();
  REQUIRE(snapshot.contains(worker));
  releaseWorker(worker);
  REQUIRE_FALSE(isOpenWorker(worker));
  REQUIRE(snapshot.contains(worker));
  REQUIRE_FALSE(openWorkerIDs().contains(worker));

  const std::string stopping = "ses_registry_stopping";
  REQUIRE_FALSE(isStopping(stopping));
  markStopping(stopping);
  markStopping(stopping);
  REQUIRE(isStopping(stopping));
  unmarkStopping(stopping);
  REQUIRE(isStopping(stopping));
  unmarkStopping(stopping);
  REQUIRE_FALSE(isStopping(stopping));
  unmarkStopping(stopping);
  REQUIRE_FALSE(isStopping(stopping));

  using lazycode::schema::codemode_agents::display;
  const Json agentRow = display(
      "agent",
      Json::array({"inspect routes", Json{{"agent", "explore"}, {"model", "openai/gpt-5"}, {"label", "routes"},
                                          {"schema", nullptr}}}));
  REQUIRE(agentRow == Json{{"prompt", "inspect routes"},
                           {"agent", "explore"},
                           {"model", "openai/gpt-5"},
                           {"label", "routes"},
                           {"schema", true}});

  const Json startRow = display(
      "agent.start",
      Json::array({Json{{"label", "worker"}, {"agent", "explore"}, {"model", "openai/gpt-5"}, {"schema", true}}}));
  REQUIRE(startRow == Json{{"label", "worker"}, {"agent", "explore"}, {"model", "openai/gpt-5"}});

  const Json llmRow = display("llm", Json::array({"classify", Json{{"agent", "explore"}, {"system", "rules"}}}));
  REQUIRE(llmRow == Json{{"prompt", "classify"}});

  const Json defaultRow = display("agent", Json::array({42, "nope"}));
  REQUIRE(defaultRow == Json{{"prompt", ""}});
  REQUIRE(display("agent", Json::array()) == Json{{"prompt", ""}});

  const std::string exact(200, 'a');
  REQUIRE(display("agent", Json::array({exact})).at("prompt").get<std::string>() == exact);
  const std::string over(201, 'a');
  const std::string truncated = display("agent", Json::array({over})).at("prompt").get<std::string>();
  REQUIRE(truncated == std::string(199, 'a') + "\xE2\x80\xA6");
}

TEST_CASE("codemode agents CallError codec", "[codemode-agents]") {
  using lazycode::schema::codemode_agents::CallError;
  const CallError error{"rate limited", true};
  const Json encoded = lazycode::schema::encodeValue(error);
  REQUIRE(encoded == Json{{"_tag", "CodeModeAgents.CallError"}, {"message", "rate limited"}, {"limit", true}});

  const auto decoded = lazycode::schema::decode<CallError>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == error);

  Json wrongTag = encoded;
  wrongTag["_tag"] = "Other";
  REQUIRE_FALSE(lazycode::schema::decode<CallError>(wrongTag).hasValue());

  Json missingLimit = encoded;
  missingLimit.erase("limit");
  REQUIRE_FALSE(lazycode::schema::decode<CallError>(missingLimit).hasValue());
}
