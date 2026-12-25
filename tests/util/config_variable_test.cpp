#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/config_variable.hpp"

using namespace lazycode::util::config_variable;
using nlohmann::json;

namespace {
const std::string WINDOWS_TOKEN = "C:\\Users\\new\\\"secret\"";
}

TEST_CASE("keeps env values unescaped when the config already parses", "[config-variable]") {
  SubstituteInput input;
  input.source = "test";
  input.dir = "/";
  input.text = R"({ "quoted": "{env:QUOTED}", "fragment": {env:FRAGMENT} })";
  input.env = EnvMap{{"QUOTED", std::string(R"(a\"b)")}, {"FRAGMENT", std::string(R"({"k":"v"})")}};
  const std::string text = substitute(input);
  REQUIRE(json::parse(text) == json{{"quoted", "a\"b"}, {"fragment", json{{"k", "v"}}}});
}

TEST_CASE("escapes env values only when raw substitution breaks JSON", "[config-variable]") {
  EnvMap env{{"WIN", WINDOWS_TOKEN}, {"MISSING", std::nullopt}};
  const std::string text = substituteEnv(R"({"path": "{env:WIN}", "gone": "x{env:MISSING}"})", env,
                                         [](const std::string &) -> std::optional<std::string> { return std::nullopt; });
  REQUIRE(json::parse(text) == json{{"path", WINDOWS_TOKEN}, {"gone", "x"}});

  // An explicitly undefined entry falls back to the process environment, while
  // an empty string stays empty.
  const EnvLookup fallback = [](const std::string &name) -> std::optional<std::string> {
    if (name == "A") return std::string("process-a");
    if (name == "B") return std::string("process-b");
    return std::nullopt;
  };
  const std::string resolved =
      substituteEnv(R"({ "a": "{env:A}", "b": "{env:B}" })",
                    EnvMap{{"A", std::nullopt}, {"B", std::string("")}}, fallback);
  REQUIRE(json::parse(resolved) == json{{"a", "process-a"}, {"b", ""}});

  // No placeholder returns the original text untouched.
  REQUIRE(substituteEnv(R"({"a":1})") == R"({"a":1})");
}

TEST_CASE("substitutes file references relative to the config and expands home", "[config-variable]") {
  SubstituteInput input;
  input.source = "virtual";
  input.dir = "/configs";
  input.text = R"({
  "token": "{file:token.txt}",
  "missing": "Bearer {file:~/missing/key}",
  "folder": "{file:.}",
  "nested": "{file:sub/../token.txt}"
})";
  std::set<std::string> references;
  input.references = &references;
  std::vector<Warning> warnings;
  Options options;
  options.home = "/home/me";
  options.readFileString = [](const std::string &path) -> std::optional<std::string> {
    if (path == "/configs/token.txt") return std::string("  file\n\"token\"\n");
    return std::nullopt;
  };
  options.warn = [&](const Warning &warning) { warnings.push_back(warning); };
  const std::string text = substitute(input, options);
  const json parsed = json::parse(text);
  REQUIRE(parsed.at("token") == "file\n\"token\"");
  REQUIRE(parsed.at("missing") == "Bearer ");
  REQUIRE(parsed.at("folder") == "");
  REQUIRE(parsed.at("nested") == "file\n\"token\"");

  const std::set<std::string> expectedReferences = {"/configs/token.txt", "/configs", "/home/me/missing/key"};
  REQUIRE(references == expectedReferences);
  REQUIRE(warnings.size() == 2);
  REQUIRE(warnings[0].message == "config file reference is missing or unreadable");
  REQUIRE(warnings[0].source == "virtual");
  REQUIRE(warnings[0].reference == "{file:~/missing/key}");
  REQUIRE(warnings[0].path == "/home/me/missing/key");
  REQUIRE(warnings[0].cause.has_value());
  REQUIRE(warnings[1].reference == "{file:.}");
  REQUIRE(warnings[1].path == "/configs");

  // References inside a line comment are left untouched and never read.
  SubstituteInput commentInput;
  commentInput.source = "virtual";
  commentInput.dir = "/configs";
  commentInput.text = "// Ignored reference: {file:.}\n{\"a\": 1}";
  int reads = 0;
  std::vector<Warning> commentWarnings;
  Options commentOptions;
  commentOptions.readFileString = [&](const std::string &) -> std::optional<std::string> {
    ++reads;
    return std::string("bad");
  };
  commentOptions.warn = [&](const Warning &warning) { commentWarnings.push_back(warning); };
  REQUIRE(substitute(commentInput, commentOptions) == commentInput.text);
  REQUIRE(reads == 0);
  REQUIRE(commentWarnings.empty());

  // Path inputs resolve relative to the file's directory, and reader errors are
  // reported as missing without failing the substitution.
  SubstituteInput fileInput;
  fileInput.path = "/project/opencode.json";
  fileInput.text = R"({"shell": "{file:shell.txt}"})";
  std::set<std::string> fileRefs;
  fileInput.references = &fileRefs;
  std::vector<Warning> fileWarnings;
  Options fileOptions;
  fileOptions.readFileString = [](const std::string &) -> std::optional<std::string> {
    throw std::runtime_error("read failed");
  };
  fileOptions.warn = [&](const Warning &warning) { fileWarnings.push_back(warning); };
  const std::string empty = substitute(fileInput, fileOptions);
  REQUIRE(json::parse(empty) == json{{"shell", ""}});
  REQUIRE(fileRefs == std::set<std::string>{"/project/shell.txt"});
  REQUIRE(fileWarnings.size() == 1);
  REQUIRE(fileWarnings[0].source == "/project/opencode.json");
  REQUIRE(fileWarnings[0].cause == std::optional<std::string>("read failed"));
}

TEST_CASE("file content escapes quotes and newlines", "[config-variable]") {
  SubstituteInput input;
  input.source = "test";
  input.dir = "/";
  input.text = R"({"content": "{file:notes.txt}"})";
  Options options;
  options.readFileString = [](const std::string &) -> std::optional<std::string> {
    return std::string("\"quoted\" \\ slash\nnext\r\n");
  };
  const std::string text = substitute(input, options);
  REQUIRE(json::parse(text) == json{{"content", "\"quoted\" \\ slash\nnext"}});
}

TEST_CASE("JSONC validation accepts comments and trailing commas but rejects broken JSON", "[config-variable]") {
  REQUIRE(validJsonc(R"({ // line
    "a": [1, 2, 3,],
    /* block */ "b": {"c": true,},
  })"));
  REQUIRE(validJsonc(R"({"escaped": "\u0041\n\"\\\/"})"));
  REQUIRE(validJsonc("null"));
  REQUIRE_FALSE(validJsonc(""));
  REQUIRE_FALSE(validJsonc(R"({"path": "C:\Users\new"})"));
  REQUIRE(validJsonc(R"({"a": 1,})"));
  REQUIRE_FALSE(validJsonc(R"({"a": 1} trailing)"));
  REQUIRE_FALSE(validJsonc(R"({"a": 01})"));
  REQUIRE_FALSE(validJsonc(R"({"a": "unterminated})"));
  REQUIRE_FALSE(validJsonc(R"({"a": 1 /* unterminated})"));
  REQUIRE_FALSE(validJsonc(R"({"a": [1,,2]})"));
  REQUIRE_FALSE(validJsonc(R"({"a": "\q"})"));
  REQUIRE_FALSE(validJsonc(R"({"a": 1)"));
}

TEST_CASE("file and env substitutions combine with escaping fallback", "[config-variable]") {
  SubstituteInput input;
  input.source = "test";
  input.dir = "/tmp/config";
  input.text = R"({"path": "{env:WIN}", "token": "{file:token.txt}"})";
  input.env = EnvMap{{"WIN", WINDOWS_TOKEN}};
  int reads = 0;
  Options options;
  options.readFileString = [&](const std::string &path) -> std::optional<std::string> {
    ++reads;
    if (path == "/tmp/config/token.txt") return std::string("abc\n");
    return std::nullopt;
  };
  const std::string text = substitute(input, options);
  REQUIRE(json::parse(text) == json{{"path", WINDOWS_TOKEN}, {"token", "abc"}});
  // The raw form failed JSON validation, so files are substituted a second time
  // with escaped environment values.
  REQUIRE(reads == 2);
}
