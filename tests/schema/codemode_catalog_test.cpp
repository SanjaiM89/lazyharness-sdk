#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../support/codemode_catalog_harness.hpp"
#include "schema/codemode_catalog.hpp"
#include "schema/codemode_instructions.hpp"
#include "schema/tool_input_repair.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::test::codemode_catalog::build;
using lazycode::test::codemode_catalog::decode;
using lazycode::test::codemode_catalog::entryName;
using lazycode::test::codemode_catalog::listing;
using lazycode::test::codemode_catalog::namespaceEntry;
using lazycode::test::codemode_catalog::pinned;
using lazycode::test::codemode_catalog::render;
using lazycode::test::codemode_catalog::tool;
using lazycode::test::codemode_catalog::update;
using lazycode::test::codemode_catalog::withHeader;
using lazycode::test::codemode_catalog::withoutName;
using lazycode::schema::codemode_catalog::Block;
using lazycode::schema::codemode_catalog::Catalog;
using lazycode::schema::codemode_catalog::Entry;
namespace cat = lazycode::schema::codemode_catalog;
namespace inst = lazycode::schema::codemode_instructions;

std::vector<Entry> world() {
  return {
      pinned("read", "Read a file."),
      tool("generate_image", "Generate an image."),
      tool("approve_alert", "Approve an alert."),
      namespaceEntry(
          "opencode",
          {
              pinned("opencode.session_create", "Create a session.\nReturns its ID."),
              tool("models", "List models."),
              namespaceEntry("session", {pinned("opencode.session.move", "Move a session.")}),
              namespaceEntry("worktree", {tool("list", "List worktrees.")}, "Worktree tools."),
          },
          "Manage OpenCode."),
      namespaceEntry("github", {tool("get_issue", "Get an issue."), tool("list_prs", "List pull requests.")}),
      namespaceEntry("browser", {}, "Drive the desktop browser."),
  };
}

std::vector<std::string> splitLines(const std::string &text) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (true) {
    const std::size_t found = text.find('\n', start);
    if (found == std::string::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    lines.push_back(text.substr(start, found - start));
    start = found + 1;
  }
  return lines;
}

std::string pad4(int value) {
  std::string text = std::to_string(value);
  while (text.size() < 4) text.insert(text.begin(), '0');
  return text;
}

const std::string &emptyNotice() {
  static const std::string value(inst::EMPTY_NOTICE);
  return value;
}

}  // namespace

TEST_CASE(
    "lists tools with signatures, other top-level tools with a sentence each, and namespaces with their descriptions",
    "[codemode-catalog]") {
  const std::string worldText = listing(render(world()));
  REQUIRE(worldText ==
          R"LC(## Tools

- tools.read({
  id: string,
}): Promise<string> // Read a file.
Other tools (look up the signature with `search(...)` before calling):
- tools.approve_alert // Approve an alert.
- tools.generate_image // Generate an image.

## Namespaces

A namespace is not a tool. Call `search({ namespace })` to find its tools.
- github
- opencode // Manage OpenCode. (more: search)
  - tools.opencode.session.move({
    id: string,
  }): Promise<string> // Move a session.
  - tools.opencode.session_create({
    id: string,
  }): Promise<string> // Create a session.
    // Returns its ID.
  - opencode.worktree // Worktree tools.)LC");
  REQUIRE(worldText.find("get_issue") == std::string::npos);
  REQUIRE(worldText.find("browser") == std::string::npos);
  REQUIRE(listing(render({namespaceEntry("github", {pinned("github.get_issue", "Get an issue.")})})) ==
          R"LC(## Namespaces

A namespace is not a tool. Call `search({ namespace })` to find its tools.
- github
  - tools.github.get_issue({
    id: string,
  }): Promise<string> // Get an issue.)LC");
}

TEST_CASE("lists other top-level tools up to a size budget, so changes past it send nothing",
          "[codemode-catalog]") {
  std::vector<Entry> many;
  many.reserve(1'000);
  for (int index = 0; index < 1'000; ++index) {
    many.push_back(tool("plugin_" + pad4(index), "Plugin. It does things."));
  }
  const std::vector<std::string> lines = splitLines(listing(render(many)));
  REQUIRE(lines.size() >= 4);
  std::vector<std::string> first(lines.begin(), lines.begin() + 4);
  REQUIRE(first == std::vector<std::string>{
                     "## Tools",
                     "",
                     "Other tools (look up the signature with `search(...)` before calling):",
                     "- tools.plugin_0000 // Plugin.",
                 });
  REQUIRE(lines.back() == "More tools aren't listed here: find them with `search(...)`.");
  std::vector<std::string> shown;
  for (const std::string &line : lines) {
    if (line.starts_with("- tools.")) shown.push_back(line);
  }
  std::size_t totalCharacters = 0;
  for (const std::string &line : shown) totalCharacters += line.size();
  REQUIRE(static_cast<double>(totalCharacters) / 4.0 <= 2'000.0);
  REQUIRE(shown.size() < 1'000);
  REQUIRE_FALSE(update(many, [&] {
    std::vector<Entry> next = many;
    next.push_back(tool("plugin_9999", "Plugin."));
    return next;
  }())
                    .has_value());
  REQUIRE_FALSE(update(many, std::vector<Entry>(many.begin(), many.end() - 1)).has_value());
  std::vector<Entry> fitting(many.begin(), many.begin() + static_cast<long>(shown.size()));
  REQUIRE(update(fitting, many) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Other tools (look up the signature with `search(...)` before calling):\n"
              "More tools aren't listed here: find them with `search(...)`."));
  REQUIRE(update(many, fitting) ==
          std::optional<std::string>("Code Mode catalog updated.\n\nEvery other tool is listed now."));
}

TEST_CASE(
    "keeps the first-registered other top-level tools within the budget, in an order that doesn't depend on load order",
    "[codemode-catalog]") {
  std::vector<Entry> plugins;
  plugins.reserve(400);
  for (int index = 0; index < 400; ++index) {
    auto item = tool("a_plugin_" + pad4(index).substr(1), "Plugin.");
    item.order = 10 + index;
    plugins.push_back(item);
  }
  std::vector<Entry> builtins;
  {
    auto image = tool("generate_image", "Generate an image.");
    image.order = 1;
    builtins.push_back(image);
    auto cd = tool("cd", "Change directory.");
    cd.order = 0;
    builtins.push_back(cd);
  }
  std::vector<Entry> all = plugins;
  all.insert(all.end(), builtins.begin(), builtins.end());
  const std::string text = listing(render(all));
  REQUIRE(text.find("- tools.cd // Change directory.\n- tools.generate_image // Generate an image.") !=
          std::string::npos);
  REQUIRE(text.find("More tools aren't listed here") != std::string::npos);
  REQUIRE(text.find("a_plugin_399") == std::string::npos);
  std::vector<Entry> few(plugins.begin(), plugins.begin() + 50);
  few.insert(few.end(), builtins.begin(), builtins.end());
  std::vector<Entry> reordered = few;
  for (Entry &entry : reordered) {
    entry.tool.order = 200 - entry.tool.order.value();
  }
  REQUIRE_FALSE(update(few, reordered).has_value());
}

TEST_CASE("renders only the no-tools notice for an empty catalog", "[codemode-catalog]") {
  REQUIRE(render({namespaceEntry("browser", {}, "Drive the desktop browser.")}) == emptyNotice());
}

TEST_CASE("reads a catalog stored before blocks in the new layout", "[codemode-catalog]") {
  const Json legacy = {
      {"total", 6},
      {"namespaces",
       Json::array({
           Json{{"name", "classify"}, {"tools", Json::array({"classify"})}, {"entries", Json::array()}},
           Json{{"name", "github"},
                {"tools", Json::array({"github.a", "github.b"})},
                {"entries", Json::array()}},
           Json{{"name", "opencode"},
                {"description", "Manage OpenCode."},
                {"tools", Json::array({"opencode.models", "opencode.session_create"})},
                {"entries",
                 Json::array({Json{
                     {"path", "opencode.session_create"},
                     {"line",
                      "  - tools.opencode.session_create({\n  id: string,\n}) // Create.\n    // More."}}})}},
           Json{{"name", "read"},
                {"tools", Json::array({"read"})},
                {"entries",
                 Json::array({Json{
                     {"path", "read"},
                     {"line", "  - tools.read({\n  path: string,\n}) // Read.\n    // More."}}})}},
       })},
  };
  REQUIRE(listing(inst::render(decode(legacy))) ==
          R"LC(## Tools

- tools.read({
  path: string,
}) // Read.
  // More.
Other tools (look up the signature with `search(...)` before calling):
- tools.classify

## Namespaces

A namespace is not a tool. Call `search({ namespace })` to find its tools.
- github
- opencode // Manage OpenCode. (more: search)
  - tools.opencode.session_create({
    id: string,
  }) // Create.
    // More.)LC");
  REQUIRE(decode(Json{{"total", 0}, {"namespaces", Json::array()}}) == build({}));
}

TEST_CASE("says nothing when unpinned tools change inside namespaces that already have some",
          "[codemode-catalog]") {
  const auto github =
      namespaceEntry("github", {tool("get_issue", "Get an issue."), tool("search_code", "Search code.")});
  std::vector<Entry> current = withoutName(world(), "github");
  current.push_back(github);
  REQUIRE_FALSE(update(world(), current).has_value());
}

TEST_CASE("sends new and changed blocks grouped by kind, outside the namespace they sit under",
          "[codemode-catalog]") {
  std::vector<Entry> current = withoutName(world(), "opencode");
  current.push_back(namespaceEntry(
      "opencode",
      {
          pinned("opencode.session_create", "Create a session.\nReturns its ID."),
          pinned("opencode.models", "List models."),
          namespaceEntry("session", {pinned("opencode.session.move", "Move a session.")}),
          namespaceEntry("worktree", {tool("list", "List worktrees.")}, "Worktree tools."),
      },
      "Manage OpenCode."));
  current.push_back(namespaceEntry("linear", {tool("issue", "Get an issue.")}));
  current.push_back(tool("cd", "Change directory. It loads AGENTS.md."));
  current.push_back(tool("generate_image", "Generate or edit an image."));
  REQUIRE(update(world(), current) ==
          std::optional<std::string>(R"LC(Code Mode catalog updated.

Added or updated tools (replaces any earlier signature):
- tools.opencode.models({
  id: string,
}): Promise<string> // List models.

Added or updated namespaces (replaces any earlier entry):
- linear
- opencode // Manage OpenCode.

Other tools (look up the signature with `search(...)` before calling):
- tools.cd // Change directory.
- tools.generate_image // Generate or edit an image.)LC"));
}

TEST_CASE("marks a namespace that stops showing all its tools, and back", "[codemode-catalog]") {
  const auto github = [](bool shown) {
    auto issue = pinned("github.get_issue", "Get an issue.");
    issue.pinned = shown;
    return std::vector<Entry>{
        namespaceEntry("github", {issue, pinned("github.create", "Create.")}),
    };
  };
  REQUIRE(update(github(true), github(false)) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Added or updated namespaces (replaces any earlier entry):\n- github (more: search)\n\n"
              "Signatures removed (search before calling; the tool may be gone): tools.github.get_issue."));
  const std::optional<std::string> restored = update(github(false), github(true));
  REQUIRE(restored.has_value());
  REQUIRE(restored->ends_with(
      "Added or updated namespaces (replaces any earlier entry):\n- github"));
}

TEST_CASE("names removed listings and folds a gone namespace's listings into it, nested ones included",
          "[codemode-catalog]") {
  std::vector<Entry> current = {
      tool("approve_alert", "Approve an alert."),
      tool("generate_image", "Generate an image."),
      namespaceEntry("github", {tool("get_issue", "Get an issue.")}),
  };
  std::vector<Entry> first = {pinned("read", "Read a file.")};
  first.insert(first.end(), current.begin(), current.end());
  REQUIRE(update(world(), first) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\nNamespaces no longer available (do not call): `opencode`."));
  std::vector<Entry> second = {tool("read", "Read a file.")};
  second.insert(second.end(), current.begin() + 1, current.end());
  REQUIRE(update(world(), second) ==
          std::optional<std::string>(R"LC(Code Mode catalog updated.

Other tools (look up the signature with `search(...)` before calling):
- tools.read // Read a file.

No longer listed (search before calling; the tool may be gone): tools.approve_alert.

Namespaces no longer available (do not call): `opencode`.)LC"));
  std::vector<Entry> withoutWorktree = world();
  for (Entry &entry : withoutWorktree) {
    if (entry.type == "namespace" && entry.ns.name == "opencode") {
      std::vector<Entry> filtered;
      for (Entry &child : entry.ns.tools) {
        if (entryName(child) != "worktree") filtered.push_back(child);
      }
      entry.ns.tools = std::move(filtered);
    }
  }
  REQUIRE(update(world(), withoutWorktree) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Namespace entries removed (search before calling): `opencode.worktree`."));
  const auto dashed = [](bool pinnedTool) {
    auto resolve = tool("resolve", "Resolve.");
    resolve.signature = "tools[\"context-7\"].resolve()";
    resolve.pinned = pinnedTool;
    return std::vector<Entry>{
        namespaceEntry("context-7", {resolve, tool("query", "Query.")}),
    };
  };
  REQUIRE(update(dashed(true), dashed(false)) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Added or updated namespaces (replaces any earlier entry):\n- context-7\n\n"
              "Signatures removed (search before calling; the tool may be gone): tools[\"context-7\"].resolve."));
  std::vector<Entry> onlyNamespaces;
  for (const Entry &entry : world()) {
    if (entry.type == "namespace") onlyNamespaces.push_back(entry);
  }
  const std::optional<std::string> summary = update(world(), onlyNamespaces);
  REQUIRE(summary.has_value());
  REQUIRE(summary->find("No other tools are listed now.") != std::string::npos);
}

TEST_CASE("keeps a nested namespace's tools when only its own line goes", "[codemode-catalog]") {
  const auto session = [](std::optional<std::string> description) {
    return std::vector<Entry>{
        namespaceEntry(
            "opencode",
            {
                pinned("opencode.models", "List models."),
                namespaceEntry("session", {pinned("opencode.session.move", "Move a session.")}, description),
            },
            "Manage OpenCode."),
    };
  };
  REQUIRE(update(session("Sessions."), session(std::nullopt)) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Namespace entries removed (search before calling): `opencode.session`."));
  REQUIRE(update(session(std::nullopt), session("Sessions.")) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Added or updated namespaces (replaces any earlier entry):\n- opencode.session // Sessions."));
}

TEST_CASE("tells the model to search, not to stop calling, when a nested namespace with only unlisted tools loses its line",
          "[codemode-catalog]") {
  const auto deep = [](std::optional<std::string> description) {
    return std::vector<Entry>{
        namespaceEntry(
            "a",
            {namespaceEntry(
                "b",
                {namespaceEntry("c", {tool("run", "Run.")}, description)},
                "B tools.")},
            "A tools."),
    };
  };
  REQUIRE(update(deep("C tools."), deep(std::nullopt)) ==
          std::optional<std::string>(
              "Code Mode catalog updated.\n\n"
              "Namespace entries removed (search before calling): `a.b.c`."));
  const std::optional<std::string> gone = update(deep("C tools."), {tool("other", "Other.")});
  REQUIRE(gone.has_value());
  REQUIRE(gone->find("Namespaces no longer available (do not call): `a`.") != std::string::npos);
}

TEST_CASE("restates the whole catalog when its header changed or either side is empty", "[codemode-catalog]") {
  const Catalog catalog = build(world());
  REQUIRE(inst::update(withHeader(catalog, "# Code Mode\n\nOlder wording."), catalog) ==
          std::optional<std::string>("Code Mode catalog updated. This catalog replaces the previous one:\n\n" +
                                     render(world())));
  const std::optional<std::string> fromEmpty = update({}, world());
  REQUIRE(fromEmpty.has_value());
  REQUIRE(fromEmpty->find("This catalog replaces the previous one:\n\n# Code Mode") != std::string::npos);
  const std::optional<std::string> toEmpty = update(world(), {});
  REQUIRE(toEmpty.has_value());
  REQUIRE(toEmpty->find("No Code Mode tools are currently available.") != std::string::npos);
}


namespace {

using lazycode::schema::tool_input_repair::toolExpression;

struct FState {
  int version = 0;
  bool pinned = false;
  std::string description;
};

struct FSpace {
  std::optional<std::string> description;
  std::vector<std::pair<std::string, FState>> tools;
  std::vector<std::pair<std::string, FSpace>> nested;
};

bool truthy(const std::optional<std::string> &value) { return value && !value->empty(); }

FState *findTool(FSpace &space, const std::string &name) {
  for (auto &[key, state] : space.tools) {
    if (key == name) return &state;
  }
  return nullptr;
}

FSpace *findNested(FSpace &space, const std::string &name) {
  for (auto &[key, nested] : space.nested) {
    if (key == name) return &nested;
  }
  return nullptr;
}

void eraseTool(FSpace &space, const std::string &name) {
  space.tools.erase(std::remove_if(space.tools.begin(), space.tools.end(),
                                   [&](const auto &item) { return item.first == name; }),
                    space.tools.end());
}

void setTool(FSpace &space, const std::string &name, const FState &state) {
  if (FState *existing = findTool(space, name)) {
    *existing = state;
  } else {
    space.tools.emplace_back(name, state);
  }
}

void eraseNested(FSpace &space, const std::string &name) {
  space.nested.erase(std::remove_if(space.nested.begin(), space.nested.end(),
                                    [&](const auto &item) { return item.first == name; }),
                     space.nested.end());
}

void setNested(FSpace &space, const std::string &name, const FSpace &nested) {
  if (FSpace *existing = findNested(space, name)) {
    *existing = nested;
  } else {
    space.nested.emplace_back(name, nested);
  }
}

std::vector<Entry> fuzzTools(const FSpace &space, const std::string &parent) {
  std::vector<Entry> out;
  for (const auto &[name, state] : space.tools) {
    out.emplace_back(cat::Tool{
        name, state.description,
        toolExpression(parent + name) + "({\n  v" + std::to_string(state.version) +
            ": string,\n}): Promise<string>",
        state.pinned, std::nullopt});
  }
  for (const auto &[name, nested] : space.nested) {
    out.emplace_back(cat::Namespace{name, nested.description, fuzzTools(nested, parent + name + ".")});
  }
  return out;
}

std::vector<std::pair<std::string, bool>> fuzzSignatures(const FSpace &space, const std::string &parent) {
  std::vector<std::pair<std::string, bool>> out;
  for (const auto &[name, state] : space.tools) {
    out.emplace_back("- " + toolExpression(parent + name) + "({", state.pinned);
  }
  for (const auto &[name, nested] : space.nested) {
    auto inner = fuzzSignatures(nested, parent + name + ".");
    out.insert(out.end(), std::make_move_iterator(inner.begin()), std::make_move_iterator(inner.end()));
  }
  return out;
}

bool hasFuzzTools(const FSpace &space) {
  if (!space.tools.empty()) return true;
  for (const auto &[name, nested] : space.nested) {
    (void)name;
    if (hasFuzzTools(nested)) return true;
  }
  return false;
}

void foldedFuzz(const FSpace &space, std::vector<const FState *> &out) {
  for (const auto &[name, state] : space.tools) {
    (void)name;
    out.push_back(&state);
  }
  for (const auto &[name, nested] : space.nested) {
    (void)name;
    if (!truthy(nested.description)) foldedFuzz(nested, out);
  }
}

std::vector<std::pair<std::string, bool>> fuzzMarkers(const FSpace &space, const std::string &parent) {
  std::vector<std::pair<std::string, bool>> out;
  for (const auto &[key, nested] : space.nested) {
    if (hasFuzzTools(nested) && (parent.empty() || truthy(nested.description))) {
      std::vector<const FState *> folded;
      foldedFuzz(nested, folded);
      bool anyPinned = false;
      bool anyUnpinned = false;
      for (const FState *state : folded) {
        if (state->pinned) anyPinned = true;
        else anyUnpinned = true;
      }
      out.emplace_back(parent + key, anyUnpinned && anyPinned);
    }
    auto inner = fuzzMarkers(nested, parent + key + ".");
    out.insert(out.end(), std::make_move_iterator(inner.begin()), std::make_move_iterator(inner.end()));
  }
  return out;
}

std::vector<std::string> splitFuzzLines(const std::string &text) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (true) {
    const std::size_t found = text.find('\n', start);
    if (found == std::string::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    lines.push_back(text.substr(start, found - start));
    start = found + 1;
  }
  return lines;
}

std::vector<std::string> splitFuzzText(const std::string &text, const std::string &separator) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const std::size_t found = text.find(separator, start);
    if (found == std::string::npos) {
      parts.push_back(text.substr(start));
      break;
    }
    parts.push_back(text.substr(start, found - start));
    start = found + separator.size();
  }
  return parts;
}

bool isWordChar(char ch) {
  return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' || ch == '$';
}

std::size_t fuzzExpressionEnd(const std::string &text, std::size_t start) {
  std::size_t pos = start;
  while (pos < text.size()) {
    if (text[pos] == '.' && pos + 1 < text.size() && isWordChar(text[pos + 1])) {
      pos += 2;
      while (pos < text.size() && isWordChar(text[pos])) ++pos;
      continue;
    }
    if (text[pos] == '[' && pos + 2 < text.size() && text[pos + 1] == '"') {
      const std::size_t close = text.find('"', pos + 2);
      if (close != std::string::npos && close + 1 < text.size() && text[close + 1] == ']') {
        pos = close + 2;
        continue;
      }
    }
    break;
  }
  return pos;
}

std::string fuzzPath(const std::string &expression) {
  std::vector<std::string> parts;
  std::size_t pos = 0;
  while (pos < expression.size()) {
    if (expression[pos] == '.' && pos + 1 < expression.size() && isWordChar(expression[pos + 1])) {
      std::size_t end = pos + 2;
      while (end < expression.size() && isWordChar(expression[end])) ++end;
      parts.push_back(expression.substr(pos + 1, end - pos - 1));
      pos = end;
      continue;
    }
    if (expression[pos] == '[' && pos + 2 < expression.size() && expression[pos + 1] == '"') {
      const std::size_t close = expression.find('"', pos + 2);
      if (close != std::string::npos && close + 1 < expression.size() && expression[close + 1] == ']') {
        parts.push_back(expression.substr(pos + 2, close - pos - 2));
        pos = close + 2;
        continue;
      }
    }
    ++pos;
  }
  std::string out;
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (index != 0) out.push_back('.');
    out += parts[index];
  }
  return out;
}

bool startsFuzzLine(const std::string &line) {
  if (line.starts_with("Other tools (look up") || line.starts_with("More tools aren't listed here")) return true;
  for (std::size_t spaces = 0; spaces <= 2; ++spaces) {
    if (line.size() >= spaces + 2 && line.compare(0, spaces, std::string(spaces, ' ')) == 0 &&
        line.compare(spaces, 2, "- ") == 0) {
      return true;
    }
  }
  return false;
}

std::string fuzzKeyOf(const std::string &line) {
  if (line.starts_with("Other tools (look up")) return "other";
  if (line.starts_with("More tools aren't listed here")) return "more";
  for (std::size_t spaces = 0; spaces <= 2; ++spaces) {
    if (line.size() >= spaces + 2 && line.compare(0, spaces, std::string(spaces, ' ')) == 0 &&
        line.compare(spaces, 2, "- ") == 0) {
      const std::size_t start = spaces + 2;
      if (line.compare(start, 5, "tools") == 0) {
        const std::size_t end = fuzzExpressionEnd(line, start + 5);
        if (end > start + 5) {
          const bool boundary = end == line.size() || line[end] == '(' ||
                                (end + 3 <= line.size() && line.compare(end, 3, " //") == 0);
          if (boundary) return "tool:" + fuzzPath(line.substr(start, end - start));
        }
      }
      std::size_t end = start;
      while (end < line.size() &&
             (isWordChar(line[end]) || line[end] == '.' || line[end] == '-')) {
        ++end;
      }
      if (end > start) {
        const bool boundary = end == line.size() ||
                              (end + 3 <= line.size() && line.compare(end, 3, " //") == 0) ||
                              (end + 2 <= line.size() && line.compare(end, 2, " (") == 0);
        if (boundary) return "namespace:" + line.substr(start, end - start);
      }
    }
  }
  return std::string();
}

std::string fuzzKeyOfOrThrow(const std::string &line) {
  const std::string key = fuzzKeyOf(line);
  if (key.empty()) throw std::runtime_error("not a listing: " + line);
  return key;
}

bool unlistedFuzz(const std::string &text) {
  if (!text.starts_with("- tools")) return false;
  const std::size_t end = fuzzExpressionEnd(text, 7);
  if (end == 7) return false;
  return end == text.size() || (end + 3 <= text.size() && text.compare(end, 3, " //") == 0);
}

std::string indentFuzz(const std::string &text) {
  std::string out = "  ";
  for (char ch : text) {
    out.push_back(ch);
    if (ch == '\n') out += "  ";
  }
  return out;
}

std::vector<std::pair<std::string, std::string>> fuzzBlocks(const std::vector<std::string> &lines,
                                                             bool indented) {
  std::vector<std::pair<std::string, std::string>> result;
  for (const std::string &line : lines) {
    if (startsFuzzLine(line)) {
      result.emplace_back(fuzzKeyOfOrThrow(line), line);
    } else if (result.empty()) {
      throw std::runtime_error("no listing before: " + line);
    } else {
      result.back().second += "\n" + line;
    }
  }
  for (auto &[key, text] : result) {
    const std::size_t colon = key.find(':');
    if (!indented && key != "other" && key != "more" && key.substr(colon + 1).find('.') != std::string::npos) {
      text = indentFuzz(text);
    }
  }
  return result;
}

std::vector<std::string> fuzzBackticks(const std::string &line) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (true) {
    const std::size_t open = line.find('`', start);
    if (open == std::string::npos) break;
    const std::size_t close = line.find('`', open + 1);
    if (close == std::string::npos) break;
    out.push_back(line.substr(open + 1, close - open - 1));
    start = close + 1;
  }
  return out;
}

std::vector<std::string> fuzzToolExpressions(const std::string &line) {
  std::vector<std::string> out;
  std::size_t pos = 0;
  while ((pos = line.find("tools", pos)) != std::string::npos) {
    const std::size_t end = fuzzExpressionEnd(line, pos + 5);
    if (end > pos + 5) {
      out.push_back(line.substr(pos, end - pos));
      pos = end;
    } else {
      pos += 5;
    }
  }
  return out;
}

void readBelief(std::map<std::string, std::string> &belief, const std::string &text) {
  if (text.empty()) return;
  if (text.find("No Code Mode tools are currently available") != std::string::npos) {
    belief.clear();
    return;
  }
  if (text.starts_with("# Code Mode") || text.find("This catalog replaces the previous one:") != std::string::npos) {
    belief.clear();
    std::vector<std::string> lines;
    for (const std::string &line : splitFuzzLines(listing(text))) {
      if (line.empty() || line.starts_with("## ") || line.starts_with("A namespace is not a tool.")) continue;
      lines.push_back(line);
    }
    for (const auto &[key, block] : fuzzBlocks(lines, true)) belief[key] = block;
    return;
  }
  for (const std::string &paragraph : splitFuzzText(text, "\n\n")) {
    const std::vector<std::string> lines = splitFuzzLines(paragraph);
    const std::string first = lines.empty() ? std::string() : lines[0];
    const std::vector<std::string> rest(lines.begin() + (lines.empty() ? 0 : 1), lines.end());
    if (first.starts_with("Added or updated")) {
      for (const auto &[key, block] : fuzzBlocks(rest, false)) belief[key] = block;
    }
    if (first.starts_with("Other tools (look up")) {
      for (const auto &[key, block] : fuzzBlocks(lines, false)) belief[key] = block;
    }
    if (first == "No other tools are listed now.") {
      for (auto it = belief.begin(); it != belief.end();) {
        if (it->first == "other" || it->first == "more" || unlistedFuzz(it->second)) {
          it = belief.erase(it);
        } else {
          ++it;
        }
      }
    }
    if (first == "Every other tool is listed now.") belief.erase("more");
    if (first.starts_with("No longer listed (")) {
      for (const std::string &match : fuzzToolExpressions(first)) belief.erase("tool:" + fuzzPath(match));
    }
    if (first.starts_with("Signatures removed")) {
      for (const std::string &match : fuzzToolExpressions(first)) belief.erase("tool:" + fuzzPath(match));
    }
    if (first.starts_with("Namespace entries removed")) {
      for (const std::string &name : fuzzBackticks(first)) belief.erase("namespace:" + name);
    }
    if (first.starts_with("Namespaces no longer available")) {
      for (const std::string &name : fuzzBackticks(first)) {
        for (auto it = belief.begin(); it != belief.end();) {
          if (it->first == "namespace:" + name || it->first.starts_with("namespace:" + name + ".") ||
              it->first.starts_with("tool:" + name + ".")) {
            it = belief.erase(it);
          } else {
            ++it;
          }
        }
      }
    }
  }
}

bool hasMoreSearchSuffix(const std::string &line) {
  static const std::string suffix = " (more: search)";
  return line.size() >= suffix.size() && line.compare(line.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool matchesMarkerLine(const std::string &line, const std::string &name) {
  for (std::size_t spaces = 0; spaces <= 2; ++spaces) {
    const std::string prefix = std::string(spaces, ' ') + "- " + name;
    if (line.compare(0, prefix.size(), prefix) == 0 &&
        (line.size() == prefix.size() || line[prefix.size()] == ' ')) {
      return true;
    }
  }
  return false;
}

}  // namespace

TEST_CASE("catalog updates match a fresh catalog", "[codemode-catalog]") {
  auto random = [](double seed) {
    return [seed]() mutable {
      seed = std::fmod(seed * 1103515245.0 + 12345.0, 2147483648.0);
      return seed / 2147483648.0;
    };
  };
  auto pickIndex = [](double value, std::size_t size) {
    return static_cast<std::size_t>(std::floor(value * static_cast<double>(size)));
  };
  struct Snapshot {
    Catalog current;
    std::vector<std::pair<std::string, bool>> expected;
    std::vector<std::pair<std::string, bool>> marked;
    std::size_t unpinned = 0;
  };
  int replacements = 0;
  int updates = 0;
  int steps = 0;
  int overBudget = 0;

  for (int seed = 1; seed <= 300; ++seed) {
    auto next = random(static_cast<double>(seed));
    auto pickString = [&](const std::vector<std::string> &items) {
      return items[pickIndex(next(), items.size())];
    };
    FSpace root;
    root.tools.emplace_back("read", FState{0, true, "Read a file.\nWith pages."});
    root.tools.emplace_back("cd", FState{0, false, "Change directory."});
    FSpace opencode;
    opencode.description = "Manage OpenCode.";
    opencode.tools.emplace_back("session_create", FState{0, true, "Create a session."});
    root.nested.emplace_back("opencode", opencode);

    std::string header = cat::header();
    auto buildCurrent = [&]() {
      return withHeader(cat::build(cat::Inventory{fuzzTools(root, "")}), header);
    };
    Catalog previous = buildCurrent();
    std::map<std::string, std::string> belief;
    readBelief(belief, inst::render(previous));

    for (int step = 0; step < 25; ++step) {
      const std::string top = pickString({"opencode", "github", "cua-driver", "machine"});
      FSpace *nestedTop = findNested(root, top);
      const std::vector<FSpace *> spaces = {
          &root,
          &root,
          nestedTop,
          nestedTop == nullptr ? nullptr : findNested(*nestedTop, "session"),
      };
      FSpace *space = spaces[pickIndex(next(), spaces.size())];
      const std::string name =
          pickString({"read", "cd", "classify", "generate_image", "approve_alert", "plugin_tool", "t1", "t2"});
      FState *state = space == nullptr ? nullptr : findTool(*space, name);
      const std::string change = pickString({"add", "add", "remove", "rename", "pin", "signature", "description",
                                             "namespace", "namespace", "namespace", "namespace-description", "nested",
                                             "nested-description", "burst", "clear", "header", "detach"});
      if (change == "add" && space != nullptr && state == nullptr) {
        setTool(*space, name, FState{0, next() < 0.3, name + " tool"});
      }
      if (change == "remove" && state != nullptr) eraseTool(*space, name);
      if (change == "rename" && state != nullptr) {
        FState moved = *state;
        eraseTool(*space, name);
        setTool(*space, name + "_v" + std::to_string(step), moved);
      }
      if (change == "pin" && state != nullptr) state->pinned = !state->pinned;
      if (change == "signature" && state != nullptr) state->version += 1;
      if (change == "description" && state != nullptr) {
        state->description = name + " " + std::to_string(step) + "\nline " + std::to_string(step);
      }
      if (change == "namespace") {
        if (findNested(root, top) != nullptr) {
          eraseNested(root, top);
        } else {
          FSpace created;
          if (next() < 0.5) created.description = top + " tools";
          created.tools.emplace_back(name, FState{0, next() < 0.3, name});
          setNested(root, top, created);
        }
      }
      if (change == "namespace-description" && findNested(root, top) != nullptr) {
        FSpace *target = findNested(root, top);
        if (next() < 0.3) target->description = std::nullopt;
        else target->description = top + " " + std::to_string(step);
      }
      if (change == "nested" && findNested(root, top) != nullptr) {
        FSpace *parent = findNested(root, top);
        if (findNested(*parent, "session") != nullptr && next() < 0.5) {
          eraseNested(*parent, "session");
        } else {
          FSpace created;
          if (next() < 0.5) created.description = "Sessions " + std::to_string(step);
          created.tools.emplace_back("move", FState{step, next() < 0.5, "Move."});
          setNested(*parent, "session", created);
        }
      }
      if (change == "nested-description") {
        FSpace *topSpace = findNested(root, top);
        FSpace *session = topSpace == nullptr ? nullptr : findNested(*topSpace, "session");
        if (session != nullptr) {
          if (!session->description) session->description = "Sessions " + std::to_string(step);
          else session->description = std::nullopt;
        }
      }
      if (change == "burst") {
        for (int index = 0; index < 50; ++index) {
          std::string description = "Burst ";
          for (int repeat = 0; repeat < 60; ++repeat) description += "tool ";
          description += ".";
          root.tools.emplace_back("burst_" + std::to_string(step) + "_" + std::to_string(index),
                                  FState{0, false, description});
        }
      }
      if (change == "clear" && next() < 0.3) {
        root.tools.clear();
        root.nested.clear();
      }
      if (change == "header") {
        header = "# Code Mode\n\nDeploy " + std::to_string(step) + ".\n\n" +
                 std::string(cat::header()).substr(std::string("# Code Mode\n\n").size());
      }
      std::optional<FSpace> detached;
      if (change == "detach") {
        FSpace *found = findNested(root, top);
        if (found != nullptr) {
          detached = *found;
          eraseNested(root, top);
        }
      }

      auto snapshot = [&]() {
        Snapshot value;
        value.current = withHeader(cat::build(cat::Inventory{fuzzTools(root, "")}), header);
        value.expected = fuzzSignatures(root, "");
        value.marked = fuzzMarkers(root, "");
        for (const auto &[key, item] : root.tools) {
          (void)key;
          if (!item.pinned) ++value.unpinned;
        }
        return value;
      };
      std::vector<Snapshot> snapshots;
      if (!detached) {
        snapshots.push_back(snapshot());
      } else {
        snapshots.push_back(snapshot());
        setNested(root, top, *detached);
        snapshots.push_back(snapshot());
      }

      for (const Snapshot &loaded : snapshots) {
        const std::string context = "seed " + std::to_string(seed) + ", step " + std::to_string(step) + ", " +
                                    change + " " + top + "." + name;
        INFO(context);
        const std::optional<std::string> text = inst::update(previous, loaded.current);
        const bool same = previous.blocks == loaded.current.blocks &&
                          (previous.header == loaded.current.header || loaded.current.blocks.empty());
        REQUIRE(!text.has_value() == same);
        steps += 1;
        if (text && !previous.blocks.empty() && !loaded.current.blocks.empty() &&
            previous.header == loaded.current.header) {
          updates += 1;
          if (text->find("This catalog replaces the previous one:") != std::string::npos) replacements += 1;
        }
        readBelief(belief, text.value_or(""));
        std::map<std::string, std::string> fresh;
        const std::string rendered = inst::render(loaded.current);
        readBelief(fresh, rendered);
        std::map<std::string, std::string> expectedBlocks;
        for (const Block &block : loaded.current.blocks) expectedBlocks[cat::key(block)] = block.text;
        REQUIRE(belief == fresh);
        REQUIRE(fresh == expectedBlocks);

        std::vector<std::string> others;
        for (const std::string &line : splitFuzzLines(rendered)) {
          const bool listed = line.starts_with("- tools") &&
                              line.find(" // ") != std::string::npos &&
                              line.find('(') == std::string::npos;
          if (listed) others.push_back(line);
        }
        const bool more = rendered.find("More tools aren't listed here") != std::string::npos;
        REQUIRE(more == (others.size() < loaded.unpinned));
        std::size_t otherChars = 0;
        for (const std::string &line : others) otherChars += line.size();
        REQUIRE(static_cast<double>(otherChars) / 4.0 <= 2000.0);
        if (more) overBudget += 1;

        const std::vector<std::string> renderedLines = splitFuzzLines(rendered);
        for (const auto &[marker, hidden] : loaded.marked) {
          std::string foundLine;
          for (const std::string &line : renderedLines) {
            if (matchesMarkerLine(line, marker)) {
              foundLine = line;
              break;
            }
          }
          REQUIRE(hasMoreSearchSuffix(foundLine) == hidden);
        }
        for (const auto &[signature, listed] : loaded.expected) {
          REQUIRE((rendered.find(signature) != std::string::npos) == listed);
        }
        previous = loaded.current;
      }
    }
  }
  REQUIRE(static_cast<double>(replacements) / static_cast<double>(updates) < 0.1);
  REQUIRE(overBudget > steps / 10);
}
