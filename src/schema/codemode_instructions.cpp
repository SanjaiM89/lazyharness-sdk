#include "schema/codemode_instructions.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "schema/tool_input_repair.hpp"

namespace lazycode::schema::codemode_instructions {

namespace cat = codemode_catalog;

namespace {

bool standalone(const cat::Block &block) {
  return block.tag == "other" || block.tag == "unlisted" || block.tag == "more" ||
         (block.tag == "tool" && block.path.size() == 1);
}

std::string joinText(const std::vector<std::string> &parts, const char *separator) {
  std::string out;
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (index != 0) out += separator;
    out += parts[index];
  }
  return out;
}

std::string joinBlocks(const std::vector<const cat::Block *> &blocks) {
  std::string out;
  for (std::size_t index = 0; index < blocks.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += blocks[index]->text;
  }
  return out;
}

std::string joinPath(const std::vector<std::string> &path) {
  std::string out;
  for (std::size_t index = 0; index < path.size(); ++index) {
    if (index != 0) out.push_back('.');
    out += path[index];
  }
  return out;
}

void addSection(std::vector<std::string> &parts, const std::string &title, const std::string &body,
                const char *separator = "\n", const char *end = "") {
  if (body.empty()) return;
  parts.push_back(title + separator + body + end);
}

std::string unindent(const std::string &text) {
  std::string out;
  std::size_t start = 0;
  while (true) {
    const std::size_t newline = text.find('\n', start);
    const std::size_t end = newline == std::string::npos ? text.size() : newline;
    const std::string line = text.substr(start, end - start);
    if (line.size() >= 2 && line[0] == ' ' && line[1] == ' ') out += line.substr(2);
    else out += line;
    if (newline == std::string::npos) break;
    out.push_back('\n');
    start = newline + 1;
  }
  return out;
}

std::string backticks(const std::vector<std::string> &names) {
  std::string out;
  for (std::size_t index = 0; index < names.size(); ++index) {
    if (index != 0) out += ", ";
    out += "`" + names[index] + "`";
  }
  return out;
}

}  // namespace

std::string render(const cat::Catalog &catalog) {
  if (catalog.blocks.empty()) return std::string(EMPTY_NOTICE);
  std::vector<const cat::Block *> standaloneBlocks;
  std::vector<const cat::Block *> namespaceBlocks;
  for (const cat::Block &block : catalog.blocks) {
    if (standalone(block)) standaloneBlocks.push_back(&block);
    else namespaceBlocks.push_back(&block);
  }
  std::vector<std::string> parts;
  parts.push_back(catalog.header);
  if (!standaloneBlocks.empty()) parts.push_back("## Tools\n\n" + joinBlocks(standaloneBlocks));
  if (!namespaceBlocks.empty()) {
    parts.push_back(
        "## Namespaces\n\nA namespace is not a tool. Call `search({ namespace })` to find its tools.\n" +
        joinBlocks(namespaceBlocks));
  }
  return joinText(parts, "\n\n");
}

std::optional<std::string> update(const cat::Catalog &previous, const cat::Catalog &current) {
  if (previous.blocks.empty() && current.blocks.empty()) return std::nullopt;
  const std::string replacement =
      "Code Mode catalog updated. This catalog replaces the previous one:\n\n" + render(current);
  if (previous.blocks.empty() || current.blocks.empty() || previous.header != current.header) {
    return replacement;
  }

  std::map<std::string, std::string> before;
  for (const cat::Block &block : previous.blocks) before[cat::key(block)] = block.text;
  std::set<std::string> after;
  for (const cat::Block &block : current.blocks) after.insert(cat::key(block));
  std::vector<const cat::Block *> upserted;
  for (const cat::Block &block : current.blocks) {
    const auto found = before.find(cat::key(block));
    if (found == before.end() || found->second != block.text) upserted.push_back(&block);
  }
  std::vector<const cat::Block *> removed;
  for (const cat::Block &block : previous.blocks) {
    if (!after.contains(cat::key(block))) removed.push_back(&block);
  }

  std::set<std::string> listedTop;
  for (const cat::Block &block : current.blocks) {
    if (block.tag == "namespace" && block.path.size() == 1) listedTop.insert(block.path[0]);
  }
  std::vector<std::vector<std::string>> dropped;
  for (const cat::Block *block : removed) {
    if (block->tag == "namespace") dropped.push_back(block->path);
  }
  std::vector<std::string> gone;
  std::vector<std::string> unlistedEntries;
  for (const std::vector<std::string> &path : dropped) {
    if (!path.empty() && listedTop.contains(path[0])) unlistedEntries.push_back(joinPath(path));
    else gone.push_back(joinPath(path));
  }
  std::vector<std::string> outer;
  for (const std::string &name : gone) {
    bool nested = false;
    for (const std::string &parent : gone) {
      if (name.starts_with(parent + ".")) {
        nested = true;
        break;
      }
    }
    if (!nested) outer.push_back(name);
  }
  std::vector<const cat::Block *> kept;
  for (const cat::Block *block : removed) {
    if (block->tag == "other" || block->tag == "more") {
      kept.push_back(block);
      continue;
    }
    const std::string path = joinPath(block->path);
    bool insideGone = false;
    for (const std::string &name : gone) {
      if (path.starts_with(name + ".")) {
        insideGone = true;
        break;
      }
    }
    if (!insideGone) kept.push_back(block);
  }

  const auto listed = [&upserted](const char *tag) {
    std::vector<std::string> values;
    for (const cat::Block *block : upserted) {
      if (block->tag != tag) continue;
      values.push_back(block->path.size() == 1 ? block->text : unindent(block->text));
    }
    return joinText(values, "\n");
  };
  const auto names = [&kept](const char *tag, const std::function<std::string(const std::string &)> &show) {
    std::vector<std::string> values;
    for (const cat::Block *block : kept) {
      if (block->tag == tag) values.push_back(show(joinPath(block->path)));
    }
    return joinText(values, ", ");
  };
  const cat::Block *heading = nullptr;
  for (const cat::Block &block : current.blocks) {
    if (block.tag == "other") {
      heading = &block;
      break;
    }
  }
  std::vector<const cat::Block *> others;
  for (const cat::Block *block : upserted) {
    if (block->tag == "unlisted" || block->tag == "other" || block->tag == "more") others.push_back(block);
  }
  const std::string unlisted =
      heading == nullptr ? std::string()
                         : names("unlisted", [](const std::string &path) {
                             return ::lazycode::schema::tool_input_repair::toolExpression(path);
                           });

  std::vector<std::string> parts;
  parts.push_back("Code Mode catalog updated.");
  addSection(parts, "Added or updated tools (replaces any earlier signature):", listed("tool"));
  addSection(parts, "Added or updated namespaces (replaces any earlier entry):", listed("namespace"));
  if (heading != nullptr && !others.empty()) {
    std::string blockText = heading->text;
    for (const cat::Block *block : others) {
      if (block->tag == "unlisted") blockText += "\n" + block->text;
    }
    for (const cat::Block *block : others) {
      if (block->tag == "more") blockText += "\n" + block->text;
    }
    parts.push_back(std::move(blockText));
  }
  if (heading != nullptr && std::any_of(kept.begin(), kept.end(), [](const cat::Block *block) {
        return block->tag == "more";
      })) {
    parts.push_back("Every other tool is listed now.");
  }
  if (heading == nullptr && std::any_of(kept.begin(), kept.end(), [](const cat::Block *block) {
        return block->tag == "other";
      })) {
    parts.push_back("No other tools are listed now.");
  }
  addSection(parts, "No longer listed (search before calling; the tool may be gone):", unlisted, " ", ".");
  addSection(parts, "Signatures removed (search before calling; the tool may be gone):",
             names("tool", [](const std::string &path) {
               return ::lazycode::schema::tool_input_repair::toolExpression(path);
             }),
             " ", ".");
  addSection(parts, "Namespaces no longer available (do not call):", backticks(outer), " ", ".");
  addSection(parts, "Namespace entries removed (search before calling):", backticks(unlistedEntries), " ", ".");
  if (parts.size() == 1) return std::nullopt;
  const std::string text = joinText(parts, "\n\n");
  return text.size() < replacement.size() ? std::optional<std::string>(text)
                                          : std::optional<std::string>(replacement);
}

::lazycode::util::instructions::List make(const std::optional<cat::Inventory> &inventory) {
  using ::lazycode::util::instructions::Definition;
  using ::lazycode::util::instructions::ReadValue;
  Definition<cat::Catalog> definition{
      .key = std::string(KEY),
      .read =
          [inventory]() -> ReadValue<cat::Catalog> {
        if (!inventory) return ReadValue<cat::Catalog>(::lazycode::util::instructions::removed);
        return ReadValue<cat::Catalog>(cat::build(*inventory));
      },
      .initial = [](const cat::Catalog &catalog) { return render(catalog); },
      .changed =
          [](const cat::Catalog &previous, const cat::Catalog &current) {
        return update(previous, current);
      },
      .removed =
          [](const cat::Catalog &) -> std::optional<std::string> {
        return std::string(REMOVED_NOTICE);
      },
  };
  return ::lazycode::util::instructions::make(std::move(definition));
}

}  // namespace lazycode::schema::codemode_instructions
