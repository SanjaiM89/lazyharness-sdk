#include "schema/formatter_builtins.hpp"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "util/fs_util.hpp"
#include "util/record.hpp"
#include "util/which.hpp"

namespace lazycode::schema::formatter_builtins {

namespace {

bool hasRecordKey(const Json &input, const std::string &field, const std::string &key) {
  if (!util::isRecord(input)) return false;
  if (!input.contains(field) || !util::isRecord(input.at(field))) return false;
  return input.at(field).contains(key);
}

bool hasDependency(const Json &input, const std::string &dependency) {
  return hasRecordKey(input, "dependencies", dependency) || hasRecordKey(input, "devDependencies", dependency);
}

std::function<std::optional<Command>()> safe(std::function<std::optional<Command>()> enabled) {
  return [enabled = std::move(enabled)]() -> std::optional<Command> {
    try {
      return enabled();
    } catch (...) {
      return std::nullopt;
    }
  };
}

Info executable(std::string name, std::vector<std::string> extensions, std::vector<std::string> args,
                const std::function<std::optional<std::string>(const std::string &)> &findExecutable) {
  auto enabled = [findExecutable, name, args = std::move(args)]() -> std::optional<Command> {
    const auto match = findExecutable(name);
    if (!match) return std::nullopt;
    Command command;
    command.reserve(args.size() + 1);
    command.push_back(*match);
    command.insert(command.end(), args.begin(), args.end());
    return command;
  };
  return Info(std::move(name), std::move(extensions), safe(std::move(enabled)));
}

const std::vector<std::string> &webExtensions() {
  static const std::vector<std::string> value = {
      ".js",   ".jsx",  ".mjs", ".cjs", ".ts",  ".tsx",  ".mts",  ".cts",  ".html",
      ".htm",  ".css",  ".scss", ".sass", ".less", ".vue",  ".svelte", ".json", ".jsonc",
      ".yaml", ".yml",  ".toml", ".xml", ".md",  ".mdx",  ".graphql", ".gql",
  };
  return value;
}

}  // namespace

std::vector<Info> make(Input input) {
  if (!input.findUp) {
    const std::string directory = input.directory;
    const std::string worktree = input.worktree;
    input.findUp = [directory, worktree](const std::string &target) {
      return util::fs_util::findUp(target, directory, worktree);
    };
  }
  if (!input.readJson) {
    input.readJson = [](const std::string &file) { return util::fs_util::readJson(file); };
  }
  if (!input.readText) {
    input.readText = [](const std::string &file) {
      return util::fs_util::readFileStringSafe(file).value_or(std::string{});
    };
  }
  if (!input.npmWhich) {
    input.npmWhich = [](const std::string &) -> std::optional<std::string> { return std::nullopt; };
  }
  if (!input.run) {
    input.run = [](const ProcessRequest &) -> std::optional<CommandOutput> { return std::nullopt; };
  }
  if (!input.findExecutable) {
    const std::string bin = input.bin;
    input.findExecutable = [bin](const std::string &name) -> std::optional<std::string> {
      const std::optional<std::string> binDirectory =
          bin.empty() ? std::nullopt : std::optional<std::string>(bin);
      return util::which::which(name, nullptr, binDirectory);
    };
  }

  const auto findUp = input.findUp;
  const auto readJson = input.readJson;
  const auto readTextRaw = input.readText;
  const auto npmWhich = input.npmWhich;
  const auto run = input.run;
  const auto findExecutable = input.findExecutable;
  const std::string directory = input.directory;

  const auto readText = [readTextRaw](const std::string &file) {
    try {
      return readTextRaw(file);
    } catch (...) {
      return std::string{};
    }
  };

  const auto commandOutput = [run, directory](Command command) -> std::optional<CommandOutput> {
    try {
      return run(ProcessRequest{std::move(command), directory});
    } catch (...) {
      return std::nullopt;
    }
  };

  const Info gofmt = executable("gofmt", {".go"}, {"-w", "$FILE"}, findExecutable);

  const Info mix = executable("mix", {".ex", ".exs", ".eex", ".heex", ".leex", ".neex", ".sface"},
                              {"format", "$FILE"}, findExecutable);

  const std::map<std::string, std::string> bunEnvironment = {{"BUN_BE_BUN", "1"}};

  const Info oxfmt = Info(
      "oxfmt", {".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".mts", ".cts"},
      safe([findUp, readJson, npmWhich]() -> std::optional<Command> {
        for (const std::string &file : findUp("package.json")) {
          if (!hasDependency(readJson(file), "oxfmt")) continue;
          const auto bin = npmWhich("oxfmt");
          if (bin) return Command{*bin, "$FILE"};
        }
        return std::nullopt;
      }),
      bunEnvironment);

  const Info prettier = Info(
      "prettier", webExtensions(),
      safe([findUp, readJson, npmWhich]() -> std::optional<Command> {
        for (const std::string &file : findUp("package.json")) {
          if (!hasDependency(readJson(file), "prettier")) continue;
          const auto bin = npmWhich("prettier");
          if (bin) return Command{*bin, "--write", "$FILE"};
        }
        return std::nullopt;
      }),
      bunEnvironment);

  const Info biome = Info(
      "biome", webExtensions(),
      safe([findUp, npmWhich]() -> std::optional<Command> {
        // Upstream resolves both lookups concurrently, so a failure from either
        // disables the formatter even when the other found a config file.
        const auto foundJson = findUp("biome.json");
        const auto foundJsonc = findUp("biome.jsonc");
        if (foundJson.empty() && foundJsonc.empty()) return std::nullopt;
        const auto bin = npmWhich("@biomejs/biome");
        if (bin) return Command{*bin, "format", "--write", "$FILE"};
        return std::nullopt;
      }),
      bunEnvironment);

  const Info zig = executable("zig", {".zig", ".zon"}, {"fmt", "$FILE"}, findExecutable);

  const Info clang = Info(
      "clang-format",
      {".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++", ".ino", ".C", ".H"},
      safe([findUp, findExecutable]() -> std::optional<Command> {
        if (findUp(".clang-format").empty()) return std::nullopt;
        const auto match = findExecutable("clang-format");
        if (match) return Command{*match, "-i", "$FILE"};
        return std::nullopt;
      }));

  const Info ktlint = executable("ktlint", {".kt", ".kts"}, {"-F", "$FILE"}, findExecutable);

  const Info ruff = Info(
      "ruff", {".py", ".pyi"},
      safe([findUp, readText, findExecutable]() -> std::optional<Command> {
        const auto bin = findExecutable("ruff");
        if (!bin) return std::nullopt;
        for (const std::string config : {"pyproject.toml", "ruff.toml", ".ruff.toml"}) {
          const auto found = findUp(config);
          if (found.empty()) continue;
          if (config != "pyproject.toml" || readText(found[0]).find("[tool.ruff]") != std::string::npos) {
            return Command{*bin, "format", "$FILE"};
          }
        }
        for (const std::string dependency : {"requirements.txt", "pyproject.toml", "Pipfile"}) {
          const auto found = findUp(dependency);
          if (!found.empty() && readText(found[0]).find("ruff") != std::string::npos) {
            return Command{*bin, "format", "$FILE"};
          }
        }
        return std::nullopt;
      }));

  const Info air = Info(
      "air", {".R"},
      safe([findExecutable, commandOutput]() -> std::optional<Command> {
        const auto bin = findExecutable("air");
        if (!bin) return std::nullopt;
        const auto output = commandOutput({*bin, "--help"});
        if (!output || output->exitCode != 0) return std::nullopt;
        const std::string &text = output->stdoutText;
        const std::string first = text.substr(0, text.find('\n'));
        if (first.find("R language") != std::string::npos && first.find("formatter") != std::string::npos) {
          return Command{*bin, "format", "$FILE"};
        }
        return std::nullopt;
      }));

  const Info uv = Info(
      "uv", {".py", ".pyi"},
      safe([findExecutable, commandOutput]() -> std::optional<Command> {
        const auto bin = findExecutable("uv");
        if (!bin) return std::nullopt;
        const auto output = commandOutput({*bin, "format", "--help"});
        if (output && output->exitCode == 0) return Command{*bin, "format", "--", "$FILE"};
        return std::nullopt;
      }));

  const Info rubocop =
      executable("rubocop", {".rb", ".rake", ".gemspec", ".ru"}, {"--autocorrect", "$FILE"}, findExecutable);
  const Info standardrb =
      executable("standardrb", {".rb", ".rake", ".gemspec", ".ru"}, {"--fix", "$FILE"}, findExecutable);
  const Info htmlbeautifier = executable("htmlbeautifier", {".erb", ".html.erb"}, {"$FILE"}, findExecutable);
  const Info dart = executable("dart", {".dart"}, {"format", "$FILE"}, findExecutable);

  const Info ocamlformat = Info(
      "ocamlformat", {".ml", ".mli"},
      safe([findUp, findExecutable]() -> std::optional<Command> {
        if (findUp(".ocamlformat").empty()) return std::nullopt;
        const auto match = findExecutable("ocamlformat");
        if (match) return Command{*match, "-i", "$FILE"};
        return std::nullopt;
      }));

  const Info terraform = executable("terraform", {".tf", ".tfvars"}, {"fmt", "$FILE"}, findExecutable);
  const Info latexindent = executable("latexindent", {".tex"}, {"-w", "-s", "$FILE"}, findExecutable);
  const Info gleam = executable("gleam", {".gleam"}, {"format", "$FILE"}, findExecutable);
  const Info shfmt = executable("shfmt", {".sh", ".bash"}, {"-w", "$FILE"}, findExecutable);
  const Info nixfmt = executable("nixfmt", {".nix"}, {"$FILE"}, findExecutable);
  const Info rustfmt = executable("rustfmt", {".rs"}, {"$FILE"}, findExecutable);

  const Info pint = Info("pint", {".php"}, safe([findUp, readJson]() -> std::optional<Command> {
    for (const std::string &file : findUp("composer.json")) {
      const Json json = readJson(file);
      if (hasRecordKey(json, "require", "laravel/pint") ||
          hasRecordKey(json, "require-dev", "laravel/pint")) {
        return Command{"./vendor/bin/pint", "$FILE"};
      }
    }
    return std::nullopt;
  }));

  const Info ormolu = executable("ormolu", {".hs"}, {"-i", "$FILE"}, findExecutable);
  const Info cljfmt = executable("cljfmt", {".clj", ".cljs", ".cljc", ".edn"}, {"fix", "--quiet", "$FILE"},
                                 findExecutable);
  const Info dfmt = executable("dfmt", {".d"}, {"-i", "$FILE"}, findExecutable);

  std::vector<Info> result;
  result.reserve(26);
  result.push_back(gofmt);
  result.push_back(mix);
  result.push_back(oxfmt);
  result.push_back(prettier);
  result.push_back(biome);
  result.push_back(zig);
  result.push_back(clang);
  result.push_back(ktlint);
  result.push_back(ruff);
  result.push_back(air);
  result.push_back(uv);
  result.push_back(rubocop);
  result.push_back(standardrb);
  result.push_back(htmlbeautifier);
  result.push_back(dart);
  result.push_back(ocamlformat);
  result.push_back(terraform);
  result.push_back(latexindent);
  result.push_back(gleam);
  result.push_back(shfmt);
  result.push_back(nixfmt);
  result.push_back(rustfmt);
  result.push_back(pint);
  result.push_back(ormolu);
  result.push_back(cljfmt);
  result.push_back(dfmt);
  return result;
}

}  // namespace lazycode::schema::formatter_builtins
