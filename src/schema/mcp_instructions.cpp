#include "schema/mcp_instructions.hpp"

#include <algorithm>
#include <utility>

namespace lazycode::schema::mcp_instructions {

namespace {

bool isSafeChar(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

std::string replaceUnsafe(const std::string &value) {
  std::string out;
  out.reserve(value.size());
  for (unsigned char c : value) out.push_back(isSafeChar(c) ? static_cast<char>(c) : '_');
  return out;
}

std::string joinLines(const std::vector<std::string> &lines) {
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += lines[index];
  }
  return out;
}

std::vector<std::string> splitLines(const std::string &text) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (true) {
    const size_t found = text.find('\n', start);
    if (found == std::string::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    lines.push_back(text.substr(start, found - start));
    start = found + 1;
  }
  return lines;
}

}  // namespace

std::string normalizedName(const std::string &name) { return replaceUnsafe(name); }

std::string namespaceName(const std::string &server) { return normalizedName(server); }

std::string toolName(const std::string &server, const std::string &tool) {
  std::string prefix = replaceUnsafe(server);
  for (char &c : prefix) {
    if (c == '.') c = '_';
  }
  return prefix + "_" + normalizedName(tool);
}

std::vector<std::string> catalogPaths(const std::vector<CatalogItem> &items, const std::string &prefix) {
  std::vector<std::string> paths;
  for (const CatalogItem &item : items) {
    const std::string path = prefix.empty() ? item.name : prefix + "." + item.name;
    if (item.tool) {
      paths.push_back(path);
    } else {
      for (std::string &nested : catalogPaths(item.tools, path)) paths.push_back(std::move(nested));
    }
  }
  return paths;
}

std::vector<Summary> visible(const std::vector<ServerInstructions> &instructions,
                             const std::vector<Tool> &tools, const Snapshot &snapshot) {
  std::set<std::string> codemode;
  if (snapshot.codeModeCatalog) {
    for (std::string &path : catalogPaths(snapshot.codeModeCatalog->tools)) codemode.insert(std::move(path));
  }
  std::vector<Summary> result;
  for (const ServerInstructions &item : instructions) {
    const std::string ns = namespaceName(item.server);
    bool inCodeMode = false;
    bool inDirect = false;
    for (const Tool &tool : tools) {
      if (tool.server != item.server) continue;
      if (codemode.contains(ns + "." + normalizedName(tool.name))) inCodeMode = true;
      if (snapshot.definitions.contains(toolName(item.server, tool.name))) inDirect = true;
    }
    if (!inCodeMode && !inDirect) continue;
    if (inCodeMode) {
      result.push_back(Summary{item.server, item.instructions, std::nullopt});
    } else {
      result.push_back(Summary{item.server, item.instructions, false});
    }
  }
  std::stable_sort(result.begin(), result.end(),
                   [](const Summary &left, const Summary &right) { return left.server < right.server; });
  return result;
}

std::vector<std::string> entries(const std::vector<Summary> &servers) {
  std::vector<std::string> lines;
  for (const Summary &server : servers) {
    lines.push_back("  <server name=\"" + server.server + "\">");
    if (server.codemode != std::optional<bool>(false)) {
      lines.push_back("    Use tools from this server through `execute` under `tools[\"" +
                      namespaceName(server.server) + "\"]`.");
    }
    for (const std::string &line : splitLines(server.instructions)) {
      lines.push_back("    " + line);
    }
    lines.push_back("  </server>");
  }
  return lines;
}

std::string render(const std::vector<Summary> &servers) {
  std::vector<std::string> lines;
  lines.push_back("<mcp_instructions>");
  for (const std::string &line : entries(servers)) lines.push_back(line);
  lines.push_back("</mcp_instructions>");
  return joinLines(lines);
}

std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current) {
  static const auto apply = ::lazycode::util::instructions::listUpdate<Summary>(
      [](const Summary &server) { return server.server; },
      [](const Summary &before, const Summary &after) {
        return before.instructions != after.instructions || before.codemode != after.codemode;
      },
      entries, render,
      "The available MCP server instructions have changed. This list supersedes the previous one.",
      "New MCP server instructions are available in addition to those previously listed:",
      "The following MCP server instructions have changed. Each entry replaces the previously listed server with the "
      "same name:",
      [](const std::string &names) {
        return "Instructions for the following MCP servers are no longer available: " + names + ".";
      });
  return apply(previous, current);
}

::lazycode::util::instructions::List load(const std::vector<ServerInstructions> &instructions,
                                          const std::vector<Tool> &tools, const Snapshot &snapshot) {
  std::vector<Summary> reachable = visible(instructions, tools, snapshot);
  ::lazycode::util::instructions::Definition<std::vector<Summary>> definition{
      .key = "core/mcp-guidance",
      .read =
          [reachable = std::move(reachable)]() -> ::lazycode::util::instructions::ReadValue<std::vector<Summary>> {
        if (reachable.empty()) return ::lazycode::util::instructions::removed;
        return reachable;
      },
      .initial = render,
      .changed = update,
      .removed =
          [](const std::vector<Summary> &) -> std::optional<std::string> {
        return "MCP server instructions are no longer available.";
      },
  };
  return ::lazycode::util::instructions::make(std::move(definition));
}

::lazycode::util::instructions::List Service::load(const Snapshot &snapshot) const {
  return mcp_instructions::load(catalog(), tools(), snapshot);
}

}  // namespace lazycode::schema::mcp_instructions

namespace lazycode::schema {
namespace mi = mcp_instructions;

mi::Summary Codec<mi::Summary>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mi::Summary out;
  out.server = fields.required<std::string>("server");
  out.instructions = fields.required<std::string>("instructions");
  out.codemode = fields.optional<bool>("codemode");
  if (out.codemode && *out.codemode != false) fields.fail("codemode", "must be false");
  return out;
}

Json Codec<mi::Summary>::encode(const mi::Summary &value) {
  Json out = Json::object();
  out["server"] = value.server;
  out["instructions"] = value.instructions;
  if (value.codemode) out["codemode"] = *value.codemode;
  return out;
}

}  // namespace lazycode::schema
