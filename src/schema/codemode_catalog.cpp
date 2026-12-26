#include "schema/codemode_catalog.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "schema/tool_input_repair.hpp"
#include "util/token.hpp"

namespace lazycode::schema::codemode_catalog {

namespace {

constexpr std::size_t BUDGET = 2'000;

const char *headerText() {
  return R"LC_HEADER(# Code Mode

The tools and namespaces below, and `search`, cannot be called directly: they only work as JavaScript inside `execute`. Every other tool you have is a normal tool call: call it directly, never inside `execute`.

Tools with signatures below are ready to call on `tools` with `await`. For any other tool (standalone tools without signatures, or tools in a namespace) call `search(...)` first and use the exact `path` and `signature` it returns, for example `await tools.github.get_issue({ ... })`. Search before saying you can't do something. Never guess names or arguments.

- search(query: string | {
  query?: string,
  namespace?: string,
  /** @integer @exclusiveMinimum 0 */
  limit?: number,
  /** @integer @minimum 0 */
  offset?: number,
}): {
  items: Array<{
      path: string,
      description: string,
      signature: string,
    }>,
  /** @integer @minimum 0 */
  remaining: number,
  next: {
      /** @integer @minimum 0 */
      offset: number,
    } | null,
})LC_HEADER";
}

bool isWhitespace(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f';
}

std::string trim(const std::string &text) {
  std::size_t start = 0;
  while (start < text.size() && isWhitespace(text[start])) ++start;
  std::size_t end = text.size();
  while (end > start && isWhitespace(text[end - 1])) --end;
  return text.substr(start, end - start);
}

std::string trimEnd(const std::string &text) {
  std::size_t end = text.size();
  while (end > 0 && isWhitespace(text[end - 1])) --end;
  return text.substr(0, end);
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

std::vector<std::string> splitDots(const std::string &text) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const std::size_t found = text.find('.', start);
    if (found == std::string::npos) {
      parts.push_back(text.substr(start));
      break;
    }
    parts.push_back(text.substr(start, found - start));
    start = found + 1;
  }
  return parts;
}

std::string joinDots(const std::vector<std::string> &path) {
  std::string out;
  for (std::size_t index = 0; index < path.size(); ++index) {
    if (index != 0) out.push_back('.');
    out += path[index];
  }
  return out;
}

std::string indentLines(const std::string &text, const char *prefix) {
  std::string out;
  out.reserve(text.size() + 16);
  std::size_t start = 0;
  while (true) {
    out += prefix;
    const std::size_t found = text.find('\n', start);
    if (found == std::string::npos) {
      out += text.substr(start);
      break;
    }
    out += text.substr(start, found - start);
    out.push_back('\n');
    start = found + 1;
  }
  return out;
}

bool described(const Namespace &ns) { return ns.description && !trim(*ns.description).empty(); }

bool hasTools(const Namespace &ns) {
  for (const Entry &entry : ns.tools) {
    if (entry.type == "tool") return true;
    if (hasTools(entry.ns)) return true;
  }
  return false;
}

void folded(const Namespace &ns, std::vector<const Tool *> &out) {
  for (const Entry &entry : ns.tools) {
    if (entry.type == "tool") {
      out.push_back(&entry.tool);
    } else if (!described(entry.ns)) {
      folded(entry.ns, out);
    }
  }
}

std::string moreSuffix(const std::vector<const Tool *> &tools) {
  bool pinned = false;
  bool unpinned = false;
  for (const Tool *tool : tools) {
    if (tool->pinned) pinned = true;
    else unpinned = true;
  }
  return pinned && unpinned ? " (more: search)" : "";
}

std::string moreSuffixForNamespace(const Namespace &ns) {
  std::vector<const Tool *> tools;
  folded(ns, tools);
  return moreSuffix(tools);
}

Block listing(const char *tag, const std::vector<std::string> &path, const std::string &head,
              const std::optional<std::string> &description, const std::string &suffix = "") {
  const std::vector<std::string> lines = splitLines(description ? trim(*description) : std::string());
  const std::string first = lines.empty() ? std::string() : lines[0];
  std::vector<std::string> out;
  std::string line = "- " + head;
  if (!first.empty()) line += " // " + trimEnd(first);
  line += suffix;
  out.push_back(std::move(line));
  for (std::size_t index = 1; index < lines.size(); ++index) {
    out.push_back(trimEnd("  // " + lines[index]));
  }
  std::string text;
  for (std::size_t index = 0; index < out.size(); ++index) {
    if (index != 0) text.push_back('\n');
    text += out[index];
  }
  if (path.size() > 1) text = indentLines(text, "  ");
  return Block{std::string(tag), path, std::move(text)};
}

std::string sentenceOf(const std::string &description) {
  const std::vector<std::string> lines = splitLines(trim(description));
  const std::string first = trim(lines.empty() ? std::string() : lines[0]);
  for (std::size_t index = 0; index < first.size(); ++index) {
    const char ch = first[index];
    if (ch == '.' || ch == '!' || ch == '?') {
      const std::size_t next = index + 1;
      if (next == first.size() || isWhitespace(first[next])) return first.substr(0, next);
    }
  }
  return first;
}

int byName(const std::string &left, const std::string &right) {
  return left < right ? -1 : left > right ? 1 : 0;
}

std::vector<Block> other(const std::vector<const Tool *> &unpinned) {
  if (unpinned.empty()) return {};
  struct Shown {
    std::string name;
    std::string text;
  };
  std::vector<Shown> shown;
  std::size_t total = 0;
  for (const Tool *tool : unpinned) {
    const std::string sentence = sentenceOf(tool->description);
    const std::string text = "- " + ::lazycode::schema::tool_input_repair::toolExpression(tool->name) +
                             (sentence.empty() ? "" : " // " + sentence);
    total += ::lazycode::util::token::estimate(text);
    if (total > BUDGET) break;
    shown.push_back(Shown{tool->name, text});
  }
  std::stable_sort(shown.begin(), shown.end(), [](const Shown &left, const Shown &right) {
    return byName(left.name, right.name) < 0;
  });
  std::vector<Block> blocks;
  blocks.push_back(Block{"other", {}, "Other tools (look up the signature with `search(...)` before calling):"});
  for (const Shown &line : shown) blocks.push_back(Block{"unlisted", {line.name}, line.text});
  if (shown.size() != unpinned.size()) {
    blocks.push_back(Block{"more", {}, "More tools aren't listed here: find them with `search(...)`."});
  }
  return blocks;
}

std::vector<Block> namespaceBlocks(const Namespace &ns, const std::vector<std::string> &parent) {
  if (!hasTools(ns)) return {};
  std::vector<std::string> path = parent;
  path.push_back(ns.name);
  std::vector<Block> blocks;
  if (parent.empty() || described(ns)) {
    blocks.push_back(listing("namespace", path, joinDots(path), ns.description, moreSuffixForNamespace(ns)));
  }
  std::vector<const Entry *> entries;
  entries.reserve(ns.tools.size());
  for (const Entry &entry : ns.tools) entries.push_back(&entry);
  std::stable_sort(entries.begin(), entries.end(), [](const Entry *left, const Entry *right) {
    const std::string &leftName = left->type == "tool" ? left->tool.name : left->ns.name;
    const std::string &rightName = right->type == "tool" ? right->tool.name : right->ns.name;
    return byName(leftName, rightName) < 0;
  });
  for (const Entry *entry : entries) {
    if (entry->type == "namespace") {
      std::vector<Block> nested = namespaceBlocks(entry->ns, path);
      blocks.insert(blocks.end(), std::make_move_iterator(nested.begin()), std::make_move_iterator(nested.end()));
    } else if (entry->tool.pinned) {
      std::vector<std::string> toolPath = path;
      toolPath.push_back(entry->tool.name);
      blocks.push_back(listing("tool", toolPath, entry->tool.signature, entry->tool.description));
    }
  }
  return blocks;
}

std::string stripLegacyIndent(const std::string &text) {
  // entry.line.replace(/^ {2}(-| {2}\/\/)/gm, "$1")
  std::string out;
  std::size_t start = 0;
  while (true) {
    const std::size_t newline = text.find('\n', start);
    const std::size_t end = newline == std::string::npos ? text.size() : newline;
    const std::string line = text.substr(start, end - start);
    if (line.size() >= 3 && line[0] == ' ' && line[1] == ' ' &&
        (line[2] == '-' || (line.size() >= 6 && line[2] == ' ' && line[3] == ' ' &&
                            line[4] == '/' && line[5] == '/'))) {
      out += line.substr(2);
    } else {
      out += line;
    }
    if (newline == std::string::npos) break;
    out.push_back('\n');
    start = newline + 1;
  }
  return out;
}

std::string indentLegacyContinuations(const std::string &text) {
  // entry.line.replace(/\n(?! {4}\/\/)/g, "\n  ")
  std::string out;
  std::size_t start = 0;
  while (true) {
    const std::size_t newline = text.find('\n', start);
    if (newline == std::string::npos) {
      out += text.substr(start);
      break;
    }
    out += text.substr(start, newline - start);
    out += '\n';
    const bool keep = text.compare(newline + 1, 6, "    //") == 0;
    if (!keep) out += "  ";
    start = newline + 1;
  }
  return out;
}

struct LegacyEntry {
  std::string path;
  std::string line;
};

struct LegacyNamespace {
  std::string name;
  std::optional<std::string> description;
  std::vector<std::string> tools;
  std::vector<LegacyEntry> entries;
};

Catalog fromLegacy(double total, const std::vector<LegacyNamespace> &namespaces) {
  Catalog catalog;
  catalog.header = header();
  if (total == 0) return catalog;
  const auto single = [](const LegacyNamespace &ns) {
    return ns.tools.size() == 1 && ns.tools[0] == ns.name;
  };
  const auto hasEntry = [](const LegacyNamespace &ns, const std::string &path) {
    for (const LegacyEntry &entry : ns.entries) {
      if (entry.path == path) return true;
    }
    return false;
  };
  for (const LegacyNamespace &ns : namespaces) {
    if (!single(ns)) continue;
    // Signature lines keep their indentation; only the listing and its description continue one level up.
    for (const LegacyEntry &entry : ns.entries) {
      Block block{"tool", {entry.path}, stripLegacyIndent(entry.line)};
      catalog.blocks.push_back(std::move(block));
    }
  }
  std::vector<Tool> otherTools;
  for (const LegacyNamespace &ns : namespaces) {
    if (single(ns) && ns.entries.empty()) {
      otherTools.push_back(Tool{ns.name, ns.description.value_or(""), "", false, std::nullopt});
    }
  }
  std::vector<const Tool *> otherPointers;
  otherPointers.reserve(otherTools.size());
  for (const Tool &tool : otherTools) otherPointers.push_back(&tool);
  std::vector<Block> otherBlocks = other(otherPointers);
  catalog.blocks.insert(catalog.blocks.end(), std::make_move_iterator(otherBlocks.begin()),
                        std::make_move_iterator(otherBlocks.end()));
  for (const LegacyNamespace &ns : namespaces) {
    if (single(ns)) continue;
    std::vector<Tool> flags;
    flags.reserve(ns.tools.size());
    for (const std::string &toolName : ns.tools) {
      flags.push_back(Tool{toolName, "", "", hasEntry(ns, toolName), std::nullopt});
    }
    std::vector<const Tool *> flagPointers;
    flagPointers.reserve(flags.size());
    for (const Tool &tool : flags) flagPointers.push_back(&tool);
    catalog.blocks.push_back(listing("namespace", {ns.name}, ns.name, ns.description, moreSuffix(flagPointers)));
    // Signature lines move under the listing; its description lines already are.
    for (const LegacyEntry &entry : ns.entries) {
      Block block{"tool", splitDots(entry.path), indentLegacyContinuations(entry.line)};
      catalog.blocks.push_back(std::move(block));
    }
  }
  return catalog;
}

}  // namespace

const std::string &header() {
  static const std::string value = headerText();
  return value;
}

std::string key(const Block &block) {
  if (block.tag == "other" || block.tag == "more") return block.tag;
  const std::string tag = block.tag == "unlisted" ? "tool" : block.tag;
  return tag + ":" + joinDots(block.path);
}

Catalog build(const Inventory &inventory) {
  std::vector<const Entry *> entries;
  entries.reserve(inventory.tools.size());
  for (const Entry &entry : inventory.tools) entries.push_back(&entry);
  std::stable_sort(entries.begin(), entries.end(), [](const Entry *left, const Entry *right) {
    const std::string &leftName = left->type == "tool" ? left->tool.name : left->ns.name;
    const std::string &rightName = right->type == "tool" ? right->tool.name : right->ns.name;
    return byName(leftName, rightName) < 0;
  });
  std::vector<const Tool *> tools;
  for (const Entry *entry : entries) {
    if (entry->type == "tool") tools.push_back(&entry->tool);
  }
  Catalog catalog;
  catalog.header = header();
  for (const Tool *tool : tools) {
    if (tool->pinned) {
      catalog.blocks.push_back(listing("tool", {tool->name}, tool->signature, tool->description));
    }
  }
  std::vector<const Tool *> unpinned;
  for (const Tool *tool : tools) {
    if (!tool->pinned) unpinned.push_back(tool);
  }
  std::stable_sort(unpinned.begin(), unpinned.end(), [](const Tool *left, const Tool *right) {
    return left->order.value_or(0.0) < right->order.value_or(0.0);
  });
  std::vector<Block> otherBlocks = other(unpinned);
  catalog.blocks.insert(catalog.blocks.end(), std::make_move_iterator(otherBlocks.begin()),
                        std::make_move_iterator(otherBlocks.end()));
  for (const Entry *entry : entries) {
    if (entry->type == "namespace") {
      std::vector<Block> blocks = namespaceBlocks(entry->ns, {});
      catalog.blocks.insert(catalog.blocks.end(), std::make_move_iterator(blocks.begin()),
                            std::make_move_iterator(blocks.end()));
    }
  }
  return catalog;
}

}  // namespace lazycode::schema::codemode_catalog

namespace lazycode::schema {

namespace cat = codemode_catalog;

cat::Block Codec<cat::Block>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cat::Block block;
  block.tag = fields.required<std::string>("_tag");
  if (block.tag == "other" || block.tag == "more") {
    block.text = fields.required<std::string>("text");
    return block;
  }
  if (block.tag != "tool" && block.tag != "namespace" && block.tag != "unlisted") {
    fields.fail("_tag", "unexpected Code Mode catalog block tag");
  }
  block.path = fields.required<std::vector<std::string>>("path");
  block.text = fields.required<std::string>("text");
  return block;
}

Json Codec<cat::Block>::encode(const cat::Block &block) {
  Json out = Json::object();
  out["_tag"] = block.tag;
  if (block.tag != "other" && block.tag != "more") out["path"] = block.path;
  out["text"] = block.text;
  return out;
}

cat::Catalog Codec<cat::Catalog>::decode(const Json &value) {
  try {
    ObjectDecoder fields(value);
    cat::Catalog catalog;
    catalog.header = fields.required<std::string>("header");
    catalog.blocks = fields.required<std::vector<cat::Block>>("blocks");
    return catalog;
  } catch (const DecodeFailure &) {
  }

  ObjectDecoder fields(value);
  const double total = fields.required<double>("total");
  const std::vector<Json> rawNamespaces = fields.required<std::vector<Json>>("namespaces");
  std::vector<cat::LegacyNamespace> namespaces;
  namespaces.reserve(rawNamespaces.size());
  for (std::size_t index = 0; index < rawNamespaces.size(); ++index) {
    ObjectDecoder nsFields(rawNamespaces[index], "namespaces." + std::to_string(index));
    cat::LegacyNamespace ns;
    ns.name = nsFields.required<std::string>("name");
    ns.description = nsFields.optional<std::string>("description");
    ns.tools = nsFields.required<std::vector<std::string>>("tools");
    const std::vector<Json> rawEntries = nsFields.required<std::vector<Json>>("entries");
    for (std::size_t entryIndex = 0; entryIndex < rawEntries.size(); ++entryIndex) {
      ObjectDecoder entryFields(rawEntries[entryIndex],
                                "namespaces." + std::to_string(index) + ".entries." +
                                    std::to_string(entryIndex));
      ns.entries.push_back(cat::LegacyEntry{entryFields.required<std::string>("path"),
                                            entryFields.required<std::string>("line")});
    }
    namespaces.push_back(std::move(ns));
  }
  return cat::fromLegacy(total, namespaces);
}

Json Codec<cat::Catalog>::encode(const cat::Catalog &catalog) {
  Json out = Json::object();
  out["header"] = catalog.header;
  out["blocks"] = encodeValue(catalog.blocks);
  return out;
}

}  // namespace lazycode::schema
