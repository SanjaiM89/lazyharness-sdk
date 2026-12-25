#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ai/claude_agent/claude/accounts.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

using namespace lazycode::ai::claude_agent::claude;
using lazycode::schema::Json;

namespace {

const std::string A = "/accounts/a";
const std::string B = "/accounts/b";
const std::string C = "/accounts/c";
const std::vector<std::string> POOL = {A, B, C};

class MemoryStorage : public accounts::Storage {
 public:
  std::map<std::string, Json> values;
  std::vector<std::string> writes;

  asio::awaitable<std::optional<Json>> get(const std::string &key) override {
    const auto found = values.find(key);
    if (found == values.end()) co_return std::nullopt;
    co_return found->second;
  }
  asio::awaitable<void> set(const std::string &key, const std::string &value) override {
    values[key] = Json(value);
    writes.push_back(key);
    co_return;
  }
};

class ScriptedSessions : public accounts::Sessions {
 public:
  std::function<void(const accounts::Request &, const std::string &, std::size_t)> onRun;
  std::vector<std::string> dirs;
  std::vector<accounts::Request> requests;

  asio::awaitable<void> run(const accounts::Request &request) override {
    std::string dir;
    if (request.connection) {
      const auto found = request.connection->find("CLAUDE_CONFIG_DIR");
      if (found != request.connection->end()) dir = found->second;
    }
    const std::size_t index = requests.size();
    requests.push_back(request);
    dirs.push_back(dir);
    if (onRun) onRun(request, dir, index);
    co_return;
  }
};

Json assistantMessage() {
  return Json{{"type", "assistant"},
              {"parent_tool_use_id", nullptr},
              {"message", Json{{"content", Json::array({Json{{"type", "text"}, {"text", "COPPER-OTTER"}}})}}}};
}

Json limitedResultMessage() {
  return Json{{"type", "result"},
              {"subtype", "success"},
              {"is_error", true},
              {"api_error_status", 429},
              {"result", "You've hit your limit"}};
}

void emitSuccess(const std::function<void(const Json &)> &emit) { emit(assistantMessage()); }

void emitLimitedResult(const std::function<void(const Json &)> &emit) {
  emit(Json{{"type", "rate_limit_event"},
            {"rate_limit_info",
             Json{{"status", "rejected"}, {"rate_limit_type", "seven_day"}, {"rateLimitType", "seven_day"},
                  {"resetsAt", 1792800000}}}});
  emit(Json{{"type", "assistant"},
            {"error", "rate_limit"},
            {"parent_tool_use_id", nullptr},
            {"message", Json::object()}});
  emit(limitedResultMessage());
}

void emitLimitUnseen(const std::function<void(const Json &)> &emit) { emitLimitedResult(emit); }

void emitLimitAfterText(const std::function<void(const Json &)> &emit) {
  emit(assistantMessage());
  emitLimitedResult(emit);
}

std::string failureResult() { return "You've hit your limit"; }

}  // namespace

TEST_CASE("claude accounts watch holds hidden messages until output is shown", "[claude-agent-accounts]") {
  std::vector<Json> emitted;
  auto watch = accounts::watch([&](const Json &message) { emitted.push_back(message); });

  const Json hiddenUser = Json{{"type", "user"}, {"message", Json::object()}};
  const Json hiddenAssistant =
      Json{{"type", "assistant"}, {"error", "rate_limit"}, {"message", Json::object()}};
  const Json hiddenRateLimit = Json{{"type", "rate_limit_event"},
                                    {"rate_limit_info", Json{{"status", "rejected"}, {"rateLimitType", "seven_day"}}}};
  watch.emit(hiddenUser);
  watch.emit(hiddenAssistant);
  watch.emit(hiddenRateLimit);
  REQUIRE(emitted.empty());
  REQUIRE_FALSE(watch.shown());
  REQUIRE_FALSE(watch.error().has_value());

  const Json visible = Json{{"type", "stream_event"}, {"event", Json{{"type", "content_block_delta"}}}};
  watch.emit(visible);
  REQUIRE((emitted == std::vector<Json>{hiddenUser, hiddenAssistant, hiddenRateLimit, visible}));
  REQUIRE(watch.shown());

  // Once shown, later traffic is not held again. A terminal limit still sets error.
  const Json terminal = Json{{"type", "result"},
                             {"subtype", "success"},
                             {"is_error", true},
                             {"api_error_status", 429},
                             {"result", "limit"}};
  watch.emit(terminal);
  REQUIRE(emitted.size() == 5);
  REQUIRE(emitted.back() == terminal);
  REQUIRE(watch.shown());
  REQUIRE(watch.error().has_value());
  REQUIRE(watch.error()->limited);

  // Assistant messages with no truthy error field are visible.
  std::vector<Json> direct;
  auto assistantWatch = accounts::watch([&](const Json &message) { direct.push_back(message); });
  const Json noError = Json{{"type", "assistant"}, {"error", false}, {"message", Json::object()}};
  assistantWatch.emit(noError);
  REQUIRE(direct == std::vector<Json>{noError});
  REQUIRE(assistantWatch.shown());

  // Flushing buffered messages directly marks the attempt shown and is idempotent.
  std::vector<Json> flushed;
  auto manual = accounts::watch([&](const Json &message) { flushed.push_back(message); });
  manual.emit(hiddenUser);
  REQUIRE(flushed.empty());
  manual.flush();
  REQUIRE(flushed == std::vector<Json>{hiddenUser});
  REQUIRE(manual.shown());
  manual.flush();
  REQUIRE(flushed == std::vector<Json>{hiddenUser});
}

TEST_CASE("claude accounts retries an unseen refusal on the next account and stays there",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t index) {
    if (index == 0)
      emitLimitUnseen(request.emit);
    else
      emitSuccess(request.emit);
  };
  std::vector<Json> emitted;
  std::vector<std::string> logs;
  accounts::Request request;
  request.sessionID = "session-a";
  request.connection = std::map<std::string, std::string>{{"ANTHROPIC_BASE_URL", "https://example.test"}};
  request.emit = [&](const Json &message) { emitted.push_back(message); };

  accounts::Options options;
  options.log = [&](const std::string &from, const std::string &to) { logs.push_back(from + "->" + to); };
  auto accounts = accounts::make(sessions, storage, options);
  runAwaitable(accounts.run(request, POOL));

  REQUIRE((sessions.dirs == std::vector<std::string>{A, B}));
  REQUIRE(logs == std::vector<std::string>{A + "->" + B});
  REQUIRE(sessions.requests[0].connection.has_value());
  REQUIRE(sessions.requests[0].connection->at("CLAUDE_CONFIG_DIR") == A);
  REQUIRE(sessions.requests[0].connection->at("ANTHROPIC_BASE_URL") == "https://example.test");
  REQUIRE(sessions.requests[1].connection->at("CLAUDE_CONFIG_DIR") == B);
  REQUIRE(storage.values.at("accounts/session-a") == Json(B));
  REQUIRE(storage.values.at("last-account") == Json(B));
  REQUIRE((emitted == std::vector<Json>{assistantMessage()}));
}

TEST_CASE("claude accounts starts a new chat on the account that last worked", "[claude-agent-accounts]") {
  MemoryStorage storage;
  storage.values["last-account"] = Json(B);
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    emitSuccess(request.emit);
  };
  accounts::Request request;
  request.sessionID = "session-b";
  request.emit = [](const Json &) {};
  auto accounts = accounts::make(sessions, storage);
  runAwaitable(accounts.run(request, POOL));

  // Rotation order starts at the last working account: b, c, a.
  REQUIRE(sessions.dirs == std::vector<std::string>{B});
  REQUIRE(storage.values.at("accounts/session-b") == Json(B));
  REQUIRE(storage.writes == std::vector<std::string>{"accounts/session-b"});
}

TEST_CASE("claude accounts starts a side call on its chat's account without moving the chat",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  storage.values["accounts/session-a"] = Json(A);
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t index) {
    if (index == 0)
      emitLimitUnseen(request.emit);
    else
      emitSuccess(request.emit);
  };
  accounts::Request request;
  request.sourceID = "session-a";
  request.emit = [](const Json &) {};
  auto accounts = accounts::make(sessions, storage);
  runAwaitable(accounts.run(request, POOL));

  REQUIRE((sessions.dirs == std::vector<std::string>{A, B}));
  REQUIRE(storage.values.at("accounts/session-a") == Json(A));
  REQUIRE(storage.values.at("last-account") == Json(B));
  REQUIRE(storage.writes == std::vector<std::string>{"last-account"});
}

TEST_CASE("claude accounts keeps a limit after output on that account and moves on the next turn",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t index) {
    if (index == 0) emitLimitAfterText(request.emit);
    if (index == 1) emitLimitUnseen(request.emit);
    if (index == 2) emitSuccess(request.emit);
  };
  std::vector<Json> firstEmitted;
  accounts::Request request;
  request.sessionID = "session-a";
  request.emit = [](const Json &) {};
  auto accounts = accounts::make(sessions, storage);

  accounts::Request first = request;
  first.emit = [&](const Json &message) { firstEmitted.push_back(message); };
  runAwaitable(accounts.run(first, POOL));

  REQUIRE(sessions.dirs == std::vector<std::string>{A});
  REQUIRE(firstEmitted.size() == 4);
  REQUIRE(firstEmitted.front() == assistantMessage());
  REQUIRE(firstEmitted.back() == limitedResultMessage());
  REQUIRE(storage.values.empty());

  runAwaitable(accounts.run(request, POOL));
  REQUIRE((sessions.dirs == std::vector<std::string>{A, A, B}));
  REQUIRE(storage.values.at("accounts/session-a") == Json(B));
}

TEST_CASE("claude accounts shows one error when every account refuses and keeps its account",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  storage.values["accounts/session-a"] = Json(A);
  storage.values["last-account"] = Json(A);
  ScriptedSessions sessions;
  bool allowSuccess = false;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    if (allowSuccess)
      emitSuccess(request.emit);
    else
      emitLimitUnseen(request.emit);
  };
  std::vector<Json> emitted;
  accounts::Request request;
  request.sessionID = "session-a";
  request.emit = [&](const Json &message) { emitted.push_back(message); };
  auto accounts = accounts::make(sessions, storage);

  runAwaitable(accounts.run(request, {A, B}));

  REQUIRE((sessions.dirs == std::vector<std::string>{A, B}));
  REQUIRE(emitted.size() == 3);
  REQUIRE(emitted.back().at("result") == Json(failureResult()));
  REQUIRE(storage.values.at("accounts/session-a") == Json(A));
  REQUIRE(storage.values.at("last-account") == Json(A));
  REQUIRE(storage.writes.empty());

  allowSuccess = true;
  runAwaitable(accounts.run(request, {A, B}));
  REQUIRE((sessions.dirs == std::vector<std::string>{A, B, A}));
}

TEST_CASE("claude accounts shows a non-limit failure without trying another account",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    request.emit(Json{{"type", "result"},
                      {"subtype", "error_during_execution"},
                      {"is_error", true},
                      {"errors", Json::array({"claude-does-not-exist"})}});
  };
  std::vector<Json> emitted;
  accounts::Request request;
  request.sessionID = "session-a";
  request.emit = [&](const Json &message) { emitted.push_back(message); };
  auto accounts = accounts::make(sessions, storage);
  runAwaitable(accounts.run(request, POOL));

  REQUIRE(sessions.dirs == std::vector<std::string>{A});
  REQUIRE(emitted.size() == 1);
  REQUIRE(emitted.front().at("errors") == Json::array({"claude-does-not-exist"}));
  REQUIRE(storage.values.empty());
}

TEST_CASE("claude accounts pins a single configDir and skips rotation for API credentials",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    emitLimitUnseen(request.emit);
  };
  auto accounts = accounts::make(sessions, storage);

  const std::string folder = "/accounts/work";
  accounts::Request pinned;
  pinned.sessionID = "session-a";
  std::vector<Json> emitted;
  pinned.emit = [&](const Json &message) { emitted.push_back(message); };
  runAwaitable(accounts.run(pinned, {folder}));

  REQUIRE(sessions.dirs == std::vector<std::string>{""});
  REQUIRE(sessions.requests[0].connection == std::nullopt);
  REQUIRE(emitted.size() == 3);
  REQUIRE(storage.values.empty());

  sessions.dirs.clear();
  sessions.requests.clear();
  emitted.clear();
  accounts::Request keyed;
  keyed.sessionID = "session-key";
  keyed.connection = std::map<std::string, std::string>{{"ANTHROPIC_API_KEY", "sk-test"}};
  keyed.emit = [&](const Json &message) { emitted.push_back(message); };
  runAwaitable(accounts.run(keyed, POOL));

  REQUIRE(sessions.dirs == std::vector<std::string>{""});
  REQUIRE(sessions.requests[0].connection->at("ANTHROPIC_API_KEY") == "sk-test");
  REQUIRE_FALSE(sessions.requests[0].connection->contains("CLAUDE_CONFIG_DIR"));
  REQUIRE(emitted.size() == 3);
  REQUIRE(storage.values.empty());
}

TEST_CASE("claude accounts starts a new fork on its parent's account before the last account",
          "[claude-agent-accounts]") {
  MemoryStorage storage;
  storage.values["accounts/session-a"] = Json(B);
  storage.values["last-account"] = Json(C);
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    emitSuccess(request.emit);
  };
  accounts::Request request;
  request.sessionID = "child-a";
  request.sourceID = "session-a";
  request.emit = [](const Json &) {};
  auto accounts = accounts::make(sessions, storage);
  runAwaitable(accounts.run(request, POOL));

  REQUIRE(sessions.dirs == std::vector<std::string>{B});
  REQUIRE(storage.values.at("accounts/child-a") == Json(B));
  REQUIRE(storage.values.at("accounts/session-a") == Json(B));
  REQUIRE(storage.values.at("last-account") == Json(B));
}

TEST_CASE("claude accounts ignores unknown and malformed saved accounts", "[claude-agent-accounts]") {
  MemoryStorage storage;
  storage.values["accounts/session-a"] = Json(42);
  storage.values["last-account"] = Json("/not/in/pool");
  ScriptedSessions sessions;
  sessions.onRun = [&](const accounts::Request &request, const std::string &, std::size_t) {
    emitSuccess(request.emit);
  };
  accounts::Request request;
  request.sessionID = "session-a";
  request.emit = [](const Json &) {};
  auto accounts = accounts::make(sessions, storage);
  runAwaitable(accounts.run(request, POOL));

  REQUIRE(sessions.dirs == std::vector<std::string>{A});
  REQUIRE(storage.values.at("accounts/session-a") == Json(A));
  REQUIRE(storage.values.at("last-account") == Json(A));
}
