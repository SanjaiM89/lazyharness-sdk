#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/formatter_builtins.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::formatter_builtins;

namespace {

namespace fmt = lazycode::schema::formatter;
using Command = fmt::Command;

struct Resolved {
  bool formatted = false;
  std::optional<Command> command;
};

Resolved formatWith(Input input, const std::string &file) {
  const std::string directory = input.directory;
  bool ran = false;
  Command command;
  fmt::Service service(directory, [&](const fmt::ProcessRequest &request) {
    ran = true;
    command = request.command;
    return fmt::ProcessResult{};
  });
  const std::vector<Info> infos = make(std::move(input));
  service.transform([infos](fmt::Editor &editor) {
    for (const Info &info : infos) editor.set(info);
  });
  const bool formatted = service.file(fmt::Target{directory + "/" + file, true});
  return Resolved{formatted, ran ? std::optional<Command>(command) : std::nullopt};
}

// Service::file expands $FILE in each argument before running the command.
Command withFile(Command command, const std::string &file) {
  const std::string path = "/work/" + file;
  for (std::string &argument : command) {
    const std::size_t at = argument.find("$FILE");
    if (at != std::string::npos) argument.replace(at, 5, path);
  }
  return command;
}

Input baseInput() {
  Input input;
  input.directory = "/work";
  input.worktree = "/work";
  input.findUp = [](const std::string &) { return std::vector<std::string>{}; };
  input.readJson = [](const std::string &) { return Json::object(); };
  input.readText = [](const std::string &) { return std::string{}; };
  input.npmWhich = [](const std::string &) -> std::optional<std::string> { return std::nullopt; };
  input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> { return std::nullopt; };
  input.findExecutable = [](const std::string &) -> std::optional<std::string> { return std::nullopt; };
  return input;
}

}  // namespace

TEST_CASE("formatter builtins list names, extensions and environments in upstream order", "[formatter-builtins]") {
  const std::vector<Info> infos = make(baseInput());
  const std::vector<std::string> expectedOrder = {
      "gofmt",   "mix",          "oxfmt",        "prettier", "biome",     "zig",    "clang-format",
      "ktlint",  "ruff",         "air",          "uv",       "rubocop",   "standardrb",
      "htmlbeautifier", "dart",   "ocamlformat",  "terraform", "latexindent", "gleam", "shfmt",
      "nixfmt",  "rustfmt",      "pint",         "ormolu",   "cljfmt",    "dfmt",
  };
  REQUIRE(infos.size() == expectedOrder.size());
  for (std::size_t index = 0; index < infos.size(); ++index) {
    CHECK(infos[index].name() == expectedOrder[index]);
  }

  const std::vector<std::string> web = {
      ".js",   ".jsx",  ".mjs", ".cjs", ".ts",  ".tsx",  ".mts",  ".cts",  ".html",
      ".htm",  ".css",  ".scss", ".sass", ".less", ".vue",  ".svelte", ".json", ".jsonc",
      ".yaml", ".yml",  ".toml", ".xml", ".md",  ".mdx",  ".graphql", ".gql",
  };
  const std::vector<std::string> ruby = {".rb", ".rake", ".gemspec", ".ru"};
  const std::map<std::string, std::vector<std::string>> expectedExtensions = {
      {"gofmt", {".go"}},
      {"mix", {".ex", ".exs", ".eex", ".heex", ".leex", ".neex", ".sface"}},
      {"oxfmt", {".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".mts", ".cts"}},
      {"prettier", web},
      {"biome", web},
      {"zig", {".zig", ".zon"}},
      {"clang-format", {".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++", ".ino", ".C", ".H"}},
      {"ktlint", {".kt", ".kts"}},
      {"ruff", {".py", ".pyi"}},
      {"air", {".R"}},
      {"uv", {".py", ".pyi"}},
      {"rubocop", ruby},
      {"standardrb", ruby},
      {"htmlbeautifier", {".erb", ".html.erb"}},
      {"dart", {".dart"}},
      {"ocamlformat", {".ml", ".mli"}},
      {"terraform", {".tf", ".tfvars"}},
      {"latexindent", {".tex"}},
      {"gleam", {".gleam"}},
      {"shfmt", {".sh", ".bash"}},
      {"nixfmt", {".nix"}},
      {"rustfmt", {".rs"}},
      {"pint", {".php"}},
      {"ormolu", {".hs"}},
      {"cljfmt", {".clj", ".cljs", ".cljc", ".edn"}},
      {"dfmt", {".d"}},
  };
  const std::set<std::string> bun = {"oxfmt", "prettier", "biome"};
  for (const Info &info : infos) {
    CHECK(info.extensions() == expectedExtensions.at(info.name()));
    if (bun.count(info.name()) == 1) {
      REQUIRE(info.environment().has_value());
      CHECK(*info.environment() == std::map<std::string, std::string>{{"BUN_BE_BUN", "1"}});
    } else {
      CHECK_FALSE(info.environment().has_value());
    }
  }
}

TEST_CASE("formatter builtins resolve executable formatters from PATH", "[formatter-builtins]") {
  struct Case {
    std::string file;
    std::string executable;
    Command expected;
  };
  const std::vector<Case> cases = {
      {"test.go", "gofmt", {"gofmt", "-w", "$FILE"}},
      {"test.ex", "mix", {"mix", "format", "$FILE"}},
      {"test.sface", "mix", {"mix", "format", "$FILE"}},
      {"test.zig", "zig", {"zig", "fmt", "$FILE"}},
      {"test.kt", "ktlint", {"ktlint", "-F", "$FILE"}},
      {"test.rb", "rubocop", {"rubocop", "--autocorrect", "$FILE"}},
      {"test.rake", "standardrb", {"standardrb", "--fix", "$FILE"}},
      {"test.erb", "htmlbeautifier", {"htmlbeautifier", "$FILE"}},
      {"test.dart", "dart", {"dart", "format", "$FILE"}},
      {"test.tf", "terraform", {"terraform", "fmt", "$FILE"}},
      {"test.tex", "latexindent", {"latexindent", "-w", "-s", "$FILE"}},
      {"test.gleam", "gleam", {"gleam", "format", "$FILE"}},
      {"test.sh", "shfmt", {"shfmt", "-w", "$FILE"}},
      {"test.nix", "nixfmt", {"nixfmt", "$FILE"}},
      {"test.rs", "rustfmt", {"rustfmt", "$FILE"}},
      {"test.hs", "ormolu", {"ormolu", "-i", "$FILE"}},
      {"test.clj", "cljfmt", {"cljfmt", "fix", "--quiet", "$FILE"}},
      {"test.d", "dfmt", {"dfmt", "-i", "$FILE"}},
  };
  for (const Case &item : cases) {
    Input input = baseInput();
    input.findExecutable = [&item](const std::string &name) -> std::optional<std::string> {
      if (name == item.executable) return "/bin/" + name;
      return std::nullopt;
    };
    const Resolved resolved = formatWith(std::move(input), item.file);
    INFO(item.file);
    REQUIRE(resolved.command.has_value());
    Command expected = item.expected;
    expected[0] = "/bin/" + expected[0];
    CHECK(*resolved.command == withFile(expected, item.file));
  }

  // A formatter whose executable is missing never runs.
  const Resolved missing = formatWith(baseInput(), "test.go");
  CHECK_FALSE(missing.formatted);
  CHECK_FALSE(missing.command.has_value());
}

TEST_CASE("formatter builtins require marker files for clang-format and ocamlformat", "[formatter-builtins]") {
  struct Case {
    std::string file;
    std::string tool;
    std::string marker;
  };
  for (const Case &item : std::vector<Case>{
           {"test.cpp", "clang-format", ".clang-format"},
           {"test.H", "clang-format", ".clang-format"},
           {"test.ml", "ocamlformat", ".ocamlformat"},
       }) {
    Input withoutMarker = baseInput();
    withoutMarker.findExecutable = [&item](const std::string &name) -> std::optional<std::string> {
      if (name == item.tool) return "/bin/" + name;
      return std::nullopt;
    };
    CHECK_FALSE(formatWith(std::move(withoutMarker), item.file).formatted);

    Input withMarker = baseInput();
    withMarker.findUp = [&item](const std::string &target) {
      if (target == item.marker) return std::vector<std::string>{"/work/" + target};
      return std::vector<std::string>{};
    };
    withMarker.findExecutable = [&item](const std::string &name) -> std::optional<std::string> {
      if (name == item.tool) return "/bin/" + name;
      return std::nullopt;
    };
    const Resolved resolved = formatWith(std::move(withMarker), item.file);
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/" + item.tool, "-i", "$FILE"}, item.file));
  }
}

TEST_CASE("formatter builtins resolve package-managed formatters", "[formatter-builtins]") {
  // Prettier walks each package.json, continues after a matching dependency
  // whose binary is absent, and reads devDependencies too.
  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "package.json") return std::vector<std::string>{"/one/package.json", "/two/package.json"};
      return std::vector<std::string>{};
    };
    std::vector<std::string> read;
    input.readJson = [&read](const std::string &file) {
      read.push_back(file);
      if (file == "/one/package.json") return Json{{"dependencies", {{"prettier", "^1.0.0"}}}};
      return Json{{"devDependencies", {{"prettier", "^2.0.0"}}}};
    };
    int npmCalls = 0;
    input.npmWhich = [&npmCalls](const std::string &name) -> std::optional<std::string> {
      ++npmCalls;
      if (name == "prettier" && npmCalls == 1) return std::nullopt;
      return "/npm/" + name;
    };
    const Resolved resolved = formatWith(std::move(input), "test.md");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/npm/prettier", "--write", "$FILE"}, "test.md"));
    CHECK(read == std::vector<std::string>{"/one/package.json", "/two/package.json"});
    CHECK(npmCalls == 2);
  }

  // A failed package.json read disables the formatter, matching Effect.orElseSucceed.
  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "package.json") return std::vector<std::string>{"/one/package.json"};
      return std::vector<std::string>{};
    };
    input.readJson = [](const std::string &) -> Json { throw std::runtime_error("bad json"); };
    input.npmWhich = [](const std::string &) -> std::optional<std::string> { return "/npm/prettier"; };
    CHECK_FALSE(formatWith(std::move(input), "test.md").formatted);
  }

  // No dependency means the package manager is never consulted.
  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "package.json") return std::vector<std::string>{"/one/package.json"};
      return std::vector<std::string>{};
    };
    int npmCalls = 0;
    input.npmWhich = [&npmCalls](const std::string &) -> std::optional<std::string> {
      ++npmCalls;
      return "/npm/prettier";
    };
    CHECK_FALSE(formatWith(std::move(input), "test.md").formatted);
    CHECK(npmCalls == 0);
  }

  // Oxfmt accepts dependencies or devDependencies and does not pass --write.
  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "package.json") return std::vector<std::string>{"/one/package.json"};
      return std::vector<std::string>{};
    };
    input.readJson = [](const std::string &) {
      return Json{{"dependencies", {{"oxfmt", "0.1.0"}}}};
    };
    input.npmWhich = [](const std::string &name) -> std::optional<std::string> { return "/npm/" + name; };
    const Resolved resolved = formatWith(std::move(input), "test.tsx");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/npm/oxfmt", "$FILE"}, "test.tsx"));
  }
}

TEST_CASE("formatter builtins resolve biome from config files and npm", "[formatter-builtins]") {
  {
    Input input = baseInput();
    input.findUp = [](const std::string &) { return std::vector<std::string>{}; };
    int npmCalls = 0;
    input.npmWhich = [&npmCalls](const std::string &) -> std::optional<std::string> {
      ++npmCalls;
      return "/npm/@biomejs/biome";
    };
    CHECK_FALSE(formatWith(std::move(input), "test.js").formatted);
    CHECK(npmCalls == 0);
  }

  {
    Input input = baseInput();
    std::vector<std::string> lookups;
    input.findUp = [&lookups](const std::string &target) {
      if (target == "package.json") return std::vector<std::string>{};
      lookups.push_back(target);
      if (target == "biome.json") return std::vector<std::string>{"/work/biome.json"};
      return std::vector<std::string>{};
    };
    input.npmWhich = [](const std::string &name) -> std::optional<std::string> { return "/npm/" + name; };
    const Resolved resolved = formatWith(std::move(input), "test.js");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command ==
          withFile(Command{"/npm/@biomejs/biome", "format", "--write", "$FILE"}, "test.js"));
    CHECK(lookups == std::vector<std::string>{"biome.json", "biome.jsonc"});
  }

  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "biome.jsonc") return std::vector<std::string>{"/work/biome.jsonc"};
      return std::vector<std::string>{};
    };
    input.npmWhich = [](const std::string &) -> std::optional<std::string> { return std::nullopt; };
    CHECK_FALSE(formatWith(std::move(input), "test.js").formatted);
  }

  // Both lookups run before the config decision, so a failure in either disables it.
  {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "biome.json") return std::vector<std::string>{"/work/biome.json"};
      if (target == "biome.jsonc") throw std::runtime_error("permission denied");
      return std::vector<std::string>{};
    };
    input.npmWhich = [](const std::string &) -> std::optional<std::string> { return "/npm/@biomejs/biome"; };
    CHECK_FALSE(formatWith(std::move(input), "test.js").formatted);
  }
}

TEST_CASE("formatter builtins resolve ruff configuration and dependency markers", "[formatter-builtins]") {
  auto ruffInput = []() {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "ruff") return "/bin/ruff";
      return std::nullopt;
    };
    return input;
  };

  {
    Input input = ruffInput();
    input.findUp = [](const std::string &target) {
      if (target == "pyproject.toml") return std::vector<std::string>{"/work/pyproject.toml"};
      return std::vector<std::string>{};
    };
    input.readText = [](const std::string &) { return std::string("[tool.ruff]\nline-length = 100\n"); };
    const Resolved resolved = formatWith(std::move(input), "test.py");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/ruff", "format", "$FILE"}, "test.py"));
  }

  {
    Input input = ruffInput();
    input.findUp = [](const std::string &target) {
      if (target == "pyproject.toml") return std::vector<std::string>{"/work/pyproject.toml"};
      return std::vector<std::string>{};
    };
    input.readText = [](const std::string &) { return std::string("[project]\nname = 'demo'"); };
    CHECK_FALSE(formatWith(std::move(input), "test.py").formatted);
  }

  {
    Input input = ruffInput();
    std::vector<std::string> readFiles;
    input.findUp = [](const std::string &target) {
      if (target == "pyproject.toml") return std::vector<std::string>{"/work/pyproject.toml"};
      if (target == "requirements.txt") return std::vector<std::string>{"/work/requirements.txt"};
      return std::vector<std::string>{};
    };
    input.readText = [&readFiles](const std::string &file) {
      readFiles.push_back(file);
      if (file == "/work/requirements.txt") return std::string("ruff==0.5.0\n");
      return std::string("[project]\n");
    };
    const Resolved resolved = formatWith(std::move(input), "test.pyi");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/ruff", "format", "$FILE"}, "test.pyi"));
    // pyproject.toml is checked as a config (no marker), then requirements.txt.
    CHECK(readFiles == std::vector<std::string>{"/work/pyproject.toml", "/work/requirements.txt"});
  }

  {
    Input input = ruffInput();
    input.findUp = [](const std::string &target) {
      if (target == "ruff.toml") return std::vector<std::string>{"/work/ruff.toml"};
      return std::vector<std::string>{};
    };
    input.readText = [](const std::string &) { return std::string{}; };
    const Resolved resolved = formatWith(std::move(input), "test.py");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/ruff", "format", "$FILE"}, "test.py"));
  }

  {
    Input input = ruffInput();
    input.findUp = [](const std::string &target) {
      if (target == "pyproject.toml") return std::vector<std::string>{"/work/pyproject.toml"};
      return std::vector<std::string>{};
    };
    input.readText = [](const std::string &) -> std::string { throw std::runtime_error("unreadable"); };
    CHECK_FALSE(formatWith(std::move(input), "test.py").formatted);
  }
}

TEST_CASE("formatter builtins resolve air and uv from help output", "[formatter-builtins]") {
  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "air") return "/bin/air";
      return std::nullopt;
    };
    std::vector<ProcessRequest> requests;
    input.run = [&requests](const ProcessRequest &request) -> std::optional<CommandOutput> {
      requests.push_back(request);
      return std::nullopt;
    };
    CHECK_FALSE(formatWith(std::move(input), "test.R").formatted);
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].command == Command{"/bin/air", "--help"});
    CHECK(requests[0].cwd == "/work");
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "air") return "/bin/air";
      return std::nullopt;
    };
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> {
      return CommandOutput{0, "An R language formatter\nformatter"};
    };
    const Resolved resolved = formatWith(std::move(input), "test.R");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/air", "format", "$FILE"}, "test.R"));
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "air") return "/bin/air";
      return std::nullopt;
    };
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> {
      return CommandOutput{0, "Air\nR language formatter"};
    };
    CHECK_FALSE(formatWith(std::move(input), "test.R").formatted);
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "air") return "/bin/air";
      return std::nullopt;
    };
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> {
      return CommandOutput{2, "An R language formatter"};
    };
    CHECK_FALSE(formatWith(std::move(input), "test.R").formatted);
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "uv") return "/bin/uv";
      return std::nullopt;
    };
    std::vector<ProcessRequest> requests;
    input.run = [&requests](const ProcessRequest &request) -> std::optional<CommandOutput> {
      requests.push_back(request);
      return CommandOutput{0, "usage"};
    };
    const Resolved resolved = formatWith(std::move(input), "test.pyi");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"/bin/uv", "format", "--", "$FILE"}, "test.pyi"));
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].command == Command{"/bin/uv", "format", "--help"});
    CHECK(requests[0].cwd == "/work");
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "uv") return "/bin/uv";
      return std::nullopt;
    };
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> {
      return CommandOutput{1, "usage"};
    };
    CHECK_FALSE(formatWith(std::move(input), "test.py").formatted);
  }

  {
    Input input = baseInput();
    input.findExecutable = [](const std::string &name) -> std::optional<std::string> {
      if (name == "uv") return "/bin/uv";
      return std::nullopt;
    };
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> {
      throw std::runtime_error("spawn failed");
    };
    CHECK_FALSE(formatWith(std::move(input), "test.py").formatted);
  }
}

TEST_CASE("formatter builtins resolve pint from composer.json and check record keys", "[formatter-builtins]") {
  auto pintInput = []() {
    Input input = baseInput();
    input.findUp = [](const std::string &target) {
      if (target == "composer.json") return std::vector<std::string>{"/one/composer.json", "/two/composer.json"};
      return std::vector<std::string>{};
    };
    return input;
  };

  {
    Input input = pintInput();
    input.readJson = [](const std::string &file) {
      if (file == "/one/composer.json") return Json{{"require", {{"laravel/framework", "*"}}}};
      return Json{{"require-dev", {{"laravel/pint", "^1.0"}}}};
    };
    const Resolved resolved = formatWith(std::move(input), "test.php");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"./vendor/bin/pint", "$FILE"}, "test.php"));
  }

  {
    Input input = pintInput();
    input.readJson = [](const std::string &) { return Json{{"require", {{"laravel/pint", nullptr}}}}; };
    const Resolved resolved = formatWith(std::move(input), "test.php");
    REQUIRE(resolved.command.has_value());
    CHECK(*resolved.command == withFile(Command{"./vendor/bin/pint", "$FILE"}, "test.php"));
  }

  {
    Input input = pintInput();
    input.readJson = [](const std::string &) { return Json{{"require", Json::array({"laravel/pint"})}}; };
    CHECK_FALSE(formatWith(std::move(input), "test.php").formatted);
  }

  {
    Input input = pintInput();
    // A non-record value in place of the manifest is rejected by isRecord.
    input.readJson = [](const std::string &) { return Json::array({"laravel/pint"}); };
    CHECK_FALSE(formatWith(std::move(input), "test.php").formatted);
  }

  {
    Input input = pintInput();
    input.readJson = [](const std::string &file) -> Json {
      if (file == "/one/composer.json") throw std::runtime_error("bad json");
      return Json{{"require", {{"laravel/pint", "*"}}}};
    };
    CHECK_FALSE(formatWith(std::move(input), "test.php").formatted);
  }
}
