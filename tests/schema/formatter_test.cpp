#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/formatter.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::formatter;

namespace {

Info commandInfo(std::string name, std::vector<std::string> extensions, Command command,
                 std::optional<std::map<std::string, std::string>> environment = std::nullopt) {
  auto enabled = [command = std::move(command)]() -> std::optional<Command> { return command; };
  return Info(std::move(name), std::move(extensions), std::move(enabled), std::move(environment));
}

}  // namespace

TEST_CASE("formatter matches extensions and never runs for a non-local target", "[formatter]") {
  struct Entry {
    std::string file;
    std::string extension;
    bool matches;
  };
  const std::vector<Entry> entries = {
      {"test.match", ".match", true},       {"test.other", ".match", false},
      {"test.MATCH", ".match", false},      {".match", ".match", false},
      {".match", "", true},                 {"README", "", true},
      {"test.part.match", ".part.match", false},
  };
  for (const Entry &entry : entries) {
    int runs = 0;
    Service service("/work", [&runs](const ProcessRequest &) {
      ++runs;
      return ProcessResult{};
    });
    service.transform([&entry](Editor &editor) {
      editor.set(commandInfo("matching", {entry.extension}, {"fmt", "$FILE"}));
    });
    const bool formatted = service.file(Target{"/work/" + entry.file, true});
    CHECK(formatted == entry.matches);
    CHECK((runs > 0) == entry.matches);
  }

  int runs = 0;
  std::vector<LogEntry> logs;
  Service service("/work",
                  [&runs](const ProcessRequest &) {
                    ++runs;
                    return ProcessResult{};
                  },
                  [&logs](const LogEntry &entry) { logs.push_back(entry); });
  service.transform([](Editor &editor) { editor.set(commandInfo("markdown", {".md"}, {"fmt", "$FILE"})); });
  CHECK_FALSE(service.file(Target{"/work/notes.md", false}));
  CHECK(runs == 0);
  CHECK(logs.empty());
  CHECK_FALSE(service.file(Target{"/work/notes.txt", true}));
  CHECK(runs == 0);
  CHECK(logs.empty());
}

TEST_CASE("formatter runs matching formatters in order and falls back after failures", "[formatter]") {
  std::vector<ProcessRequest> requests;
  std::vector<LogEntry> logs;
  Service service(
      "/work",
      [&requests](const ProcessRequest &request) {
        requests.push_back(request);
        if (request.command.empty()) return ProcessResult{};
        if (request.command[0] == "fail") return ProcessResult{false, {}, 1};
        if (request.command[0] == "spawn") return ProcessResult{true, "spawn ENOENT", 0};
        return ProcessResult{};
      },
      [&logs](const LogEntry &entry) { logs.push_back(entry); });

  service.transform([](Editor &editor) {
    editor.set(commandInfo("first", {".seq"}, {"fail", "$FILE:$FILE"}, std::map<std::string, std::string>{{"A", "1"}}));
    editor.set(commandInfo("second", {".seq"}, {"spawn", "$FILE"}));
    editor.set(commandInfo("third", {".seq"}, {"ok", "$FILE"}));
  });

  CHECK(service.file(Target{"/work/test.seq", true}));
  REQUIRE(requests.size() == 3);
  CHECK(requests[0].command == Command{"fail", "/work/test.seq:$FILE"});
  CHECK(requests[0].cwd == "/work");
  REQUIRE(requests[0].environment.has_value());
  CHECK(requests[0].environment->at("A") == "1");
  CHECK(requests[1].command == Command{"spawn", "/work/test.seq"});
  CHECK_FALSE(requests[1].environment.has_value());
  CHECK(requests[2].command == Command{"ok", "/work/test.seq"});

  REQUIRE(logs.size() == 5);
  const Json expectedCommand = Json::array({"fail", "/work/test.seq:$FILE"});
  CHECK(logs[0].level == "info");
  CHECK(logs[0].message == "formatting file");
  CHECK(logs[0].fields.at("file") == "/work/test.seq");
  CHECK(logs[0].fields.at("command") == expectedCommand);

  CHECK(logs[1].level == "error");
  CHECK(logs[1].message == "formatter exited unsuccessfully");
  CHECK(logs[1].fields.at("command") == expectedCommand);
  CHECK(logs[1].fields.at("exitCode") == 1);

  CHECK(logs[2].level == "info");
  CHECK(logs[2].message == "formatting file");
  CHECK(logs[2].fields.at("command") == Json::array({"spawn", "/work/test.seq"}));

  CHECK(logs[3].level == "error");
  CHECK(logs[3].message == "failed to format file");
  CHECK(logs[3].fields.at("error") == "spawn ENOENT");
  CHECK(logs[3].fields.at("command") == Json::array({"spawn", "/work/test.seq"}));

  CHECK(logs[4].level == "info");
  CHECK(logs[4].message == "formatting file");
  CHECK(logs[4].fields.at("command") == Json::array({"ok", "/work/test.seq"}));

  // No formatter succeeded when every match fails.
  int calls = 0;
  Service failing("/work", [&calls](const ProcessRequest &) {
    ++calls;
    return ProcessResult{false, {}, 2};
  });
  failing.transform([](Editor &editor) { editor.set(commandInfo("only", {".x"}, {"fail", "$FILE"})); });
  CHECK_FALSE(failing.file(Target{"/work/a.x", true}));
  CHECK(calls == 1);
}

TEST_CASE("formatter caches successful commands until state reloads", "[formatter]") {
  int resolved = 0;
  std::string suffix = "A";
  std::vector<Command> commands;
  Service service("/work", [&commands](const ProcessRequest &request) {
    commands.push_back(request.command);
    return ProcessResult{};
  });
  service.transform([&](Editor &editor) {
    const std::string current = suffix;
    editor.set(Info("reload", {".reload"}, [&resolved, current]() -> std::optional<Command> {
      ++resolved;
      return Command{"append", current, "$FILE"};
    }));
  });

  CHECK(service.file(Target{"/work/test.reload", true}));
  CHECK(resolved == 1);
  CHECK(service.file(Target{"/work/test.reload", true}));
  CHECK(resolved == 1);
  REQUIRE(commands.size() == 2);
  CHECK(commands[0] == Command{"append", "A", "/work/test.reload"});
  CHECK(commands[1] == Command{"append", "A", "/work/test.reload"});

  suffix = "B";
  service.reload();
  CHECK(resolved == 1);
  CHECK(service.file(Target{"/work/test.reload", true}));
  CHECK(resolved == 2);
  REQUIRE(commands.size() == 3);
  CHECK(commands[2] == Command{"append", "B", "/work/test.reload"});
}

TEST_CASE("formatter does not cache a disabled resolution", "[formatter]") {
  int resolved = 0;
  int runs = 0;
  std::vector<LogEntry> logs;
  Service service(
      "/work",
      [&runs](const ProcessRequest &) {
        ++runs;
        return ProcessResult{};
      },
      [&logs](const LogEntry &entry) { logs.push_back(entry); });
  service.transform([&](Editor &editor) {
    editor.set(Info("toggle", {".opt"}, [&resolved]() -> std::optional<Command> {
      ++resolved;
      if (resolved == 1) return std::nullopt;
      return Command{"fmt", "$FILE"};
    }));
  });

  CHECK_FALSE(service.file(Target{"/work/a.opt", true}));
  CHECK(resolved == 1);
  CHECK(runs == 0);
  CHECK(logs.empty());

  CHECK(service.file(Target{"/work/a.opt", true}));
  CHECK(resolved == 2);
  CHECK(runs == 1);
  CHECK(logs.size() == 1);

  // The successful command is now cached for this formatter identity.
  CHECK(service.file(Target{"/work/a.opt", true}));
  CHECK(resolved == 2);
  CHECK(runs == 2);
  CHECK(logs.size() == 2);
}

TEST_CASE("formatter editor replaces same-named formatters in place and removes by name", "[formatter]") {
  int runs = 0;
  std::vector<Command> commands;
  Service service("/work", [&](const ProcessRequest &request) {
    ++runs;
    commands.push_back(request.command);
    const bool succeeds = request.command[0] == "replacement" || request.command[0] == "second";
    return ProcessResult{false, {}, succeeds ? 0 : 1};
  });
  service.transform([](Editor &editor) {
    editor.set(commandInfo("first", {".x"}, {"old", "$FILE"}));
    editor.set(commandInfo("second", {".x"}, {"second", "$FILE"}));
  });
  CHECK(service.file(Target{"/work/a.x", true}));
  CHECK(commands.back() == Command{"second", "/work/a.x"});

  commands.clear();
  service.transform([](Editor &editor) { editor.set(commandInfo("first", {".x"}, {"replacement", "$FILE"})); });
  CHECK(service.file(Target{"/work/a.x", true}));
  CHECK(commands == std::vector<Command>{{"replacement", "/work/a.x"}});

  commands.clear();
  service.transform([](Editor &editor) { editor.remove("first"); });
  CHECK(service.file(Target{"/work/a.x", true}));
  CHECK(commands == std::vector<Command>{{"second", "/work/a.x"}});

  commands.clear();
  service.transform([](Editor &editor) { editor.remove("second"); });
  CHECK_FALSE(service.file(Target{"/work/a.x", true}));
  CHECK(commands.empty());

  const Info info("named", {".one", ".two"}, []() -> std::optional<Command> { return std::nullopt; },
                  std::map<std::string, std::string>{{"KEY", "value"}});
  CHECK(info.name() == "named");
  CHECK(info.extensions() == std::vector<std::string>{".one", ".two"});
  REQUIRE(info.environment().has_value());
  CHECK(info.environment()->at("KEY") == "value");
}

TEST_CASE("formatter expands JavaScript replacement patterns from the file path", "[formatter]") {
  Command seen;
  Service service("/work", [&seen](const ProcessRequest &request) {
    seen = request.command;
    return ProcessResult{};
  });
  service.transform([](Editor &editor) { editor.set(commandInfo("fmt", {".md"}, {"fmt", "$FILE"})); });
  CHECK(service.file(Target{"/tmp/$&/notes.md", true}));
  CHECK(seen == Command{"fmt", "/tmp/$FILE/notes.md"});

  CHECK(service.file(Target{"/tmp/$$/notes.md", true}));
  CHECK(seen == Command{"fmt", "/tmp/$/notes.md"});
}
