#include "ai/claude_agent/tools/server.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "ai/claude_agent/tools/names.hpp"

namespace lazycode::ai::claude_agent::tools::server {

using lazycode::schema::Json;

Json info() { return Json{{"name", NAME}, {"version", VERSION}}; }

Json capabilities() { return Json{{"tools", Json::object()}}; }

Json tool(const ai::schema::ToolDefinition &definition) {
  Json inputSchema = definition.inputSchema.is_null() ? Json{{"type", "object"}} : definition.inputSchema;
  return Json{{"name", names::shortName(definition.name)},
              {"description", definition.description},
              {"inputSchema", std::move(inputSchema)},
              {"annotations", Json{{"readOnlyHint", false}}},
              {"_meta", Json{{"anthropic/alwaysLoad", true},
                             {"anthropic/maxResultSizeChars", MAX_RESULT_SIZE_CHARS}}}};
}

std::vector<Json> definitions(const std::vector<ai::schema::ToolDefinition> &tools) {
  std::vector<Json> out;
  out.reserve(tools.size());
  for (const auto &definition : tools) out.push_back(tool(definition));
  return out;
}

Json list(const std::vector<ai::schema::ToolDefinition> &tools) {
  return Json{{"tools", Json(definitions(tools))}};
}

asio::awaitable<Json> call(const std::vector<ai::schema::ToolDefinition> &tools,
                           pending::Pending &pendingCalls, const std::string &name) {
  const std::string full = std::string(names::PREFIX) + name;
  std::vector<std::string> names;
  names.reserve(tools.size());
  for (const auto &definition : tools) names.push_back(definition.name);
  if (!names::original(full, names)) {
    throw std::runtime_error("Claude Code called an unregistered OpenCode tool: " + full);
  }
  co_return co_await pendingCalls.call(full);
}

}  // namespace lazycode::ai::claude_agent::tools::server
