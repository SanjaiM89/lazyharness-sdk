#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codemode_catalog.hpp"
#include "schema/codemode_instructions.hpp"

namespace lazycode::test::codemode_catalog {

namespace cat = lazycode::schema::codemode_catalog;
namespace inst = lazycode::schema::codemode_instructions;

inline cat::Tool tool(const std::string &name, const std::string &description, bool pinned = false) {
  return cat::Tool{name, description, "tools." + name + "({\n  q: string,\n}): Promise<string>", pinned,
                   std::nullopt};
}

inline cat::Namespace namespaceEntry(const std::string &name, std::vector<cat::Entry> tools,
                                     std::optional<std::string> description = std::nullopt) {
  return cat::Namespace{name, std::move(description), std::move(tools)};
}

inline cat::Tool pinned(const std::string &path, const std::string &description) {
  const std::size_t dot = path.rfind('.');
  const std::string name = dot == std::string::npos ? path : path.substr(dot + 1);
  return cat::Tool{name, description, "tools." + path + "({\n  id: string,\n}): Promise<string>", true,
                   std::nullopt};
}

inline cat::Catalog build(const std::vector<cat::Entry> &tools) {
  return cat::build(cat::Inventory{tools});
}

inline std::string render(const std::vector<cat::Entry> &tools) {
  return inst::render(build(tools));
}

inline std::optional<std::string> update(const std::vector<cat::Entry> &previous,
                                         const std::vector<cat::Entry> &current) {
  return inst::update(build(previous), build(current));
}

inline cat::Catalog decode(const lazycode::schema::Json &value) {
  return lazycode::schema::decodeSync<cat::Catalog>(value);
}

inline cat::Catalog withHeader(const cat::Catalog &catalog, const std::string &header) {
  return cat::Catalog{header, catalog.blocks};
}

inline std::string listing(const std::string &text) {
  const std::size_t position = text.find("\n\n## ");
  if (position == std::string::npos) return text.size() > 1 ? text.substr(1) : std::string();
  return text.substr(position + 2);
}

inline std::string entryName(const cat::Entry &entry) {
  return entry.type == "tool" ? entry.tool.name : entry.ns.name;
}

inline std::vector<cat::Entry> withoutName(const std::vector<cat::Entry> &entries, const std::string &name) {
  std::vector<cat::Entry> out;
  for (const cat::Entry &entry : entries) {
    if (entryName(entry) != name) out.push_back(entry);
  }
  return out;
}

}  // namespace lazycode::test::codemode_catalog
