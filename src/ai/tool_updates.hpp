#pragma once

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/route/request.hpp"

namespace lazycode::ai {

// "add", "remove" or "replace".
using ToolUpdate = std::string;

// What a protocol can send in place of a Message.tools marker; the model's
// tools.updates narrows it.
struct ToolUpdateEncoding {
  std::vector<ToolUpdate> kinds;
  // Whether the marker at this message index can be sent where it is.
  // Defaults to anywhere.
  std::function<bool(const route::Request &request, size_t index)> placeable;
  // Whether a tool can be added or removed in place. Defaults to every tool.
  std::function<bool(const schema::ToolEntry &)> declarable;
};

inline std::optional<schema::ToolChanges> toolsUpdate(const schema::Message &message) {
  if (const auto *system = std::get_if<schema::SystemMessage>(&message)) return system->tools;
  return std::nullopt;
}

// Whether any marker adds a tool, so a request without top-level tools still
// declares some.
template <class Request>
bool addsTools(const Request &request) {
  for (const auto &message : request.messages) {
    const auto update = toolsUpdate(message);
    if (update && !update->add.empty()) return true;
  }
  return false;
}

template <class Item>
const std::string &nameOf(const Item &item) {
  return item.name;
}

inline std::string nameOf(const schema::ToolEntry &entry) {
  return std::visit(
      [](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, schema::ToolDefinition>) return item.name;
        else return item->name;
      },
      entry);
}

// Apply one change: removals first, then additions replace a same-named item
// in place or append.
template <class Item>
std::vector<Item> foldTools(const std::vector<Item> &tools, const std::vector<Item> &add,
                            const std::vector<std::string> &remove) {
  std::vector<std::pair<std::string, Item>> added;
  for (const auto &item : add) {
    const auto found = std::find_if(added.begin(), added.end(), [&](const auto &pair) { return pair.first == nameOf(item); });
    if (found != added.end()) {
      found->second = item;
    } else {
      added.emplace_back(nameOf(item), item);
    }
  }
  std::vector<Item> kept;
  for (const auto &item : tools) {
    if (std::find(remove.begin(), remove.end(), nameOf(item)) != remove.end()) continue;
    const auto replacement = std::find_if(added.begin(), added.end(), [&](const auto &pair) { return pair.first == nameOf(item); });
    kept.push_back(replacement == added.end() ? item : replacement->second);
  }
  std::vector<Item> out = kept;
  for (const auto &[name, item] : added) {
    const bool declared = std::any_of(kept.begin(), kept.end(), [&](const auto &keptItem) { return nameOf(keptItem) == name; });
    if (!declared) out.push_back(item);
  }
  return out;
}

// Lower namespaces to flat definitions for protocols without a native
// namespace construct. Leaf names join their namespace path with `_`.
inline std::vector<schema::ToolDefinition> flattenTools(const std::vector<schema::ToolEntry> &tools,
                                                       std::vector<std::string> path = {}) {
  std::vector<schema::ToolDefinition> flat;
  for (const auto &tool : tools) {
    if (const auto *ns = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) {
      path.push_back((*ns)->name);
      const auto nested = flattenTools((*ns)->tools, path);
      path.pop_back();
      flat.insert(flat.end(), nested.begin(), nested.end());
      continue;
    }
    const auto &definition = std::get<schema::ToolDefinition>(tool);
    if (path.empty()) {
      flat.push_back(definition);
      continue;
    }
    schema::ToolDefinition renamed = definition;
    std::string name;
    for (const auto &segment : path) name += segment + "_";
    renamed.name = name + definition.name;
    flat.push_back(std::move(renamed));
  }
  // A Map keeps the first position of a name with the last value.
  std::vector<schema::ToolDefinition> out;
  std::map<std::string, size_t> position;
  for (const auto &definition : flat) {
    const auto found = position.find(definition.name);
    if (found == position.end()) {
      position[definition.name] = out.size();
      out.push_back(definition);
    } else {
      out[found->second] = definition;
    }
  }
  return out;
}

inline std::vector<std::string> toolNames(const std::vector<schema::ToolEntry> &tools) {
  std::vector<std::string> names;
  for (const auto &tool : flattenTools(tools)) names.push_back(tool.name);
  return names;
}

// Flattened names in `before` that `after` no longer has.
inline std::vector<std::string> withdrawnTools(const std::vector<schema::ToolEntry> &before,
                                              const std::vector<schema::ToolEntry> &after) {
  const auto afterNames = toolNames(after);
  std::vector<std::string> out;
  for (const auto &name : toolNames(before)) {
    if (std::find(afterNames.begin(), afterNames.end(), name) == afterNames.end()) out.push_back(name);
  }
  return out;
}

struct PlanStep {
  size_t index = 0;
  bool native = false;
  std::vector<schema::ToolEntry> tools;
  schema::ToolChanges changes;
};

// Fold the declarations up to the last one this route can't send in place
// into the leading one, and keep later markers in place, trimmed to their
// effective changes. `supported` is the model's tools.updates the protocol's
// encoding covers; upstream reads it from the request's model.
template <class Request>
Request planToolUpdates(const Request &request, const std::vector<ToolUpdate> &supported,
                        const std::optional<ToolUpdateEncoding> &encoding = std::nullopt) {
  struct Change {
    size_t index;
    schema::ToolChanges changes;
  };
  std::vector<Change> updates;
  for (size_t index = 0; index < request.messages.size(); ++index) {
    const auto update = toolsUpdate(request.messages[index]);
    if (update) updates.push_back(Change{index, *update});
  }
  if (updates.empty()) return request;

  const auto declarable = [&](const schema::ToolEntry &tool) {
    return encoding && encoding->declarable ? encoding->declarable(tool) : true;
  };
  size_t firstTurn = request.messages.size();
  for (size_t index = 0; index < request.messages.size(); ++index) {
    if (schema::role(request.messages[index]) != "system") {
      firstTurn = index;
      break;
    }
  }

  std::vector<schema::ToolEntry> tools = request.tools;
  std::vector<std::string> declared;
  for (const auto &tool : request.tools) {
    if (const auto *definition = std::get_if<schema::ToolDefinition>(&tool)) declared.push_back(definition->name);
    if (const auto *ns = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) declared.push_back((*ns)->name);
  }
  std::vector<PlanStep> steps;

  for (const auto &change : updates) {
    std::vector<std::string> added;
    for (const auto &tool : change.changes.add) {
      if (const auto *definition = std::get_if<schema::ToolDefinition>(&tool)) added.push_back(definition->name);
      if (const auto *ns = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) added.push_back((*ns)->name);
    }
    std::vector<schema::ToolEntry> removed;
    for (const auto &tool : tools) {
      const std::string name = std::visit([](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, schema::ToolDefinition>) return item.name;
        else return item->name;
      }, tool);
      const bool removing = std::find(change.changes.remove.begin(), change.changes.remove.end(), name) != change.changes.remove.end();
      if (removing && std::find(added.begin(), added.end(), name) == added.end()) removed.push_back(tool);
    }

    std::vector<std::string> kinds;
    if (!removed.empty() || !withdrawnTools(tools, foldTools(tools, change.changes.add, change.changes.remove)).empty()) {
      kinds.push_back("remove");
    }
    for (const auto &name : added) {
      kinds.push_back(std::find(declared.begin(), declared.end(), name) != declared.end() ? "replace" : "add");
    }

    const bool allSupported = std::all_of(kinds.begin(), kinds.end(), [&](const std::string &kind) {
      return std::find(supported.begin(), supported.end(), kind) != supported.end();
    });
    bool allDeclarable = true;
    for (const auto &tool : change.changes.add) allDeclarable = allDeclarable && declarable(tool);
    for (const auto &tool : removed) allDeclarable = allDeclarable && declarable(tool);
    bool placeable = true;
    if (encoding && encoding->placeable) {
      if constexpr (std::is_same_v<Request, route::Request>)
        placeable = encoding->placeable(request, change.index);
    }
    const bool native = firstTurn != request.messages.size() && change.index > firstTurn && allSupported &&
                        allDeclarable && placeable;

    tools = foldTools(tools, change.changes.add, change.changes.remove);
    for (const auto &name : added) {
      if (std::find(declared.begin(), declared.end(), name) == declared.end()) declared.push_back(name);
    }

    PlanStep step;
    step.index = change.index;
    step.native = native;
    step.tools = tools;
    step.changes.add = change.changes.add;
    for (const auto &tool : removed) {
      step.changes.remove.push_back(std::visit(
          [](const auto &item) -> std::string {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, schema::ToolDefinition>) return item.name;
            else return item->name;
          },
          tool));
    }
    steps.push_back(std::move(step));
  }

  long long cut = -1;
  for (long long index = static_cast<long long>(steps.size()) - 1; index >= 0; --index) {
    if (!steps[static_cast<size_t>(index)].native) {
      cut = index;
      break;
    }
  }
  std::map<size_t, schema::ToolChanges> kept;
  for (size_t index = static_cast<size_t>(cut + 1); index < steps.size(); ++index) kept[steps[index].index] = steps[index].changes;

  Request out = request;
  out.tools = cut >= 0 ? steps[static_cast<size_t>(cut)].tools : request.tools;
  out.messages.clear();
  for (size_t index = 0; index < request.messages.size(); ++index) {
    const auto *message = std::get_if<schema::SystemMessage>(&request.messages[index]);
    if (!message || !message->tools) {
      out.messages.push_back(request.messages[index]);
      continue;
    }
    const auto found = kept.find(index);
    if (found != kept.end() && (!found->second.add.empty() || !found->second.remove.empty())) {
      schema::SystemMessage next = *message;
      next.tools = found->second;
      out.messages.push_back(next);
      continue;
    }
    if (message->content.empty()) continue;
    schema::SystemMessage next;
    next.id = message->id;
    next.content = message->content;
    out.messages.push_back(next);
  }
  return out;
}

// Fold every marker into the top-level tools.
template <class Request>
Request foldToolUpdates(const Request &request) {
  return planToolUpdates(request, {});
}

// The changes this route sends in place: the model's `tools.updates` that the
// protocol's encoding covers.
std::vector<ToolUpdate> toolUpdateKinds(const route::Request &request);
// planToolUpdates with the route's supported kinds and encoding.
route::Request planToolUpdates(const route::Request &request);

// Rewrite the tools each marker adds, keeping the request identity when there
// are no markers.
template <class Request>
Request mapToolUpdates(const Request &request,
                       const std::function<std::vector<schema::ToolEntry>(const std::vector<schema::ToolEntry> &)> &transform) {
  bool any = false;
  for (const auto &message : request.messages) {
    if (toolsUpdate(message)) {
      any = true;
      break;
    }
  }
  if (!any) return request;
  Request out = request;
  for (auto &message : out.messages) {
    if (auto *system = std::get_if<schema::SystemMessage>(&message); system && system->tools) {
      system->tools->add = transform(system->tools->add);
    }
  }
  return out;
}

}  // namespace lazycode::ai
