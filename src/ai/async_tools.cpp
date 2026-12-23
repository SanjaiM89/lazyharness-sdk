#include "ai/async_tools.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "ai/api_internal.hpp"
#include "ai/route/wire.hpp"
#include "ai/tool_updates.hpp"

namespace lazycode::ai::async_tools {

namespace {

using schema::Message;
using schema::ToolEntry;
using schema::ToolResultPart;

struct Folded {
  std::vector<Message> messages;
  bool changed = false;
};

// A running call's final result takes its first running result's place, and
// later results for it are dropped. A call still running keeps its running
// result as an ordinary one.
Folded foldResults(const std::vector<Message> &messages) {
  std::set<std::string> running;
  std::map<std::string, ToolResultPart> finals;
  for (const auto &message : messages) {
    const auto *tool = std::get_if<schema::ToolMessage>(&message);
    if (tool == nullptr) continue;
    for (const auto &part : tool->content) {
      if (part.running)
        running.insert(part.id);
      else if (running.count(part.id) != 0 && finals.count(part.id) == 0)
        finals[part.id] = part;
    }
  }
  if (running.empty()) return Folded{.messages = messages, .changed = false};

  std::set<std::string> placed;
  // A tool message left empty may have separated two assistant messages,
  // which join so roles still alternate.
  bool dropped = false;
  std::vector<Message> folded;
  for (const auto &message : messages) {
    if (const auto *assistant = std::get_if<schema::AssistantMessage>(&message)) {
      if (dropped && !folded.empty()) {
        if (auto *previous = std::get_if<schema::AssistantMessage>(&folded.back())) {
          schema::AssistantMessage joined = *previous;
          joined.content.insert(joined.content.end(), assistant->content.begin(), assistant->content.end());
          folded.back() = std::move(joined);
          dropped = false;
          continue;
        }
      }
    }
    dropped = false;
    const auto *tool = std::get_if<schema::ToolMessage>(&message);
    if (tool == nullptr) {
      folded.push_back(message);
      continue;
    }
    std::vector<ToolResultPart> content;
    for (const auto &part : tool->content) {
      if (running.count(part.id) == 0) {
        content.push_back(part);
        continue;
      }
      if (!placed.insert(part.id).second) continue;
      const auto found = finals.find(part.id);
      ToolResultPart result = found == finals.end() ? part : found->second;
      result.running = false;
      content.push_back(std::move(result));
    }
    if (content.empty()) {
      dropped = true;
      continue;
    }
    schema::ToolMessage next = *tool;
    next.content = std::move(content);
    folded.push_back(std::move(next));
  }
  return Folded{.messages = std::move(folded), .changed = true};
}

bool hasAsync(const std::vector<ToolEntry> &tools) {
  for (const auto &tool : tools) {
    if (const auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) {
      if (hasAsync((*space)->tools)) return true;
    } else if (std::get<schema::ToolDefinition>(tool).async) {
      return true;
    }
  }
  return false;
}

std::vector<ToolEntry> ordinary(const std::vector<ToolEntry> &tools) {
  std::vector<ToolEntry> out;
  out.reserve(tools.size());
  for (const auto &tool : tools) {
    if (const auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) {
      auto next = std::make_shared<schema::ToolNamespace>(**space);
      next->tools = ordinary((*space)->tools);
      out.push_back(std::move(next));
      continue;
    }
    schema::ToolDefinition definition = std::get<schema::ToolDefinition>(tool);
    definition.async = std::nullopt;
    out.push_back(std::move(definition));
  }
  return out;
}

}  // namespace

bool asyncToolsEnabled(const route::Request &request) {
  const auto wire = api_internal::httpApi(request.model);
  const bool protocol = wire && wire->protocol.asyncTools;
  const bool model = request.model.language && request.model.language->capabilities &&
                     request.model.language->capabilities->tools &&
                     request.model.language->capabilities->tools->async.value_or(false);
  return protocol && model;
}

route::Request applyAsyncTools(const route::Request &request) {
  if (asyncToolsEnabled(request)) return request;
  const Folded folded = foldResults(request.messages);

  std::vector<ToolEntry> declared = request.tools;
  for (const auto &message : request.messages) {
    const auto update = toolsUpdate(message);
    if (!update) continue;
    declared.insert(declared.end(), update->add.begin(), update->add.end());
  }
  if (!folded.changed && !hasAsync(declared)) return request;

  route::Request out = request;
  out.tools = ordinary(request.tools);
  out.messages.clear();
  for (const auto &message : folded.messages) {
    const auto *system = std::get_if<schema::SystemMessage>(&message);
    if (system != nullptr && system->tools) {
      schema::SystemMessage next = *system;
      next.tools->add = ordinary(system->tools->add);
      out.messages.push_back(std::move(next));
      continue;
    }
    out.messages.push_back(message);
  }
  return out;
}

}  // namespace lazycode::ai::async_tools
