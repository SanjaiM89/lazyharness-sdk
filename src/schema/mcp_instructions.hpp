#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/instructions.hpp"

namespace lazycode::schema::mcp_instructions {

struct CatalogItem {
  std::string name;
  // True for a tool; false for a namespace with nested tools.
  bool tool = true;
  std::vector<CatalogItem> tools;
};

struct Catalog {
  std::vector<CatalogItem> tools;
};

struct Snapshot {
  std::set<std::string> definitions;
  std::optional<Catalog> codeModeCatalog;
};

struct ServerInstructions {
  std::string server;
  std::string instructions;
};

struct Tool {
  std::string server;
  std::string name;
  // `false` keeps the server's tools direct instead of in Code Mode.
  std::optional<bool> codemode;
};

struct Summary {
  std::string server;
  std::string instructions;
  // Absent means the server's tools are reachable through Code Mode.
  std::optional<bool> codemode;

  bool operator==(const Summary &) const = default;
};

// Tool registry namespace and names for MCP tools.
std::string namespaceName(const std::string &server);
std::string normalizedName(const std::string &name);
std::string toolName(const std::string &server, const std::string &tool);

std::vector<std::string> catalogPaths(const std::vector<CatalogItem> &items,
                                      const std::string &prefix = "");
std::vector<Summary> visible(const std::vector<ServerInstructions> &instructions,
                             const std::vector<Tool> &tools, const Snapshot &snapshot);

std::vector<std::string> entries(const std::vector<Summary> &servers);
std::string render(const std::vector<Summary> &servers);
std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current);

// Builds the `core/mcp-guidance` source from the reachable server instructions.
::lazycode::util::instructions::List load(const std::vector<ServerInstructions> &instructions,
                                          const std::vector<Tool> &tools, const Snapshot &snapshot);

// Injected equivalent of the McpInstructions service.
struct Service {
  std::function<std::vector<ServerInstructions>()> catalog;
  std::function<std::vector<Tool>()> tools;

  ::lazycode::util::instructions::List load(const Snapshot &snapshot) const;
};

}  // namespace lazycode::schema::mcp_instructions

namespace lazycode::schema {

template <>
struct Codec<mcp_instructions::Summary> {
  static mcp_instructions::Summary decode(const Json &value);
  static Json encode(const mcp_instructions::Summary &value);
};

}  // namespace lazycode::schema
