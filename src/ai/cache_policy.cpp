#include "ai/cache_policy.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

#include "ai/effort_updates.hpp"
#include "ai/tool_updates.hpp"

namespace lazycode::ai::cache_policy {

namespace {

using schema::CacheHint;
using schema::CachePolicyObject;
using schema::Message;
using schema::SystemPart;
using schema::ToolEntry;

const CachePolicyObject AUTO{.tools = true, .system = true, .messages = Json{{"tail", 1}}};
const CachePolicyObject NONE{};

// Per-part facts: whether a cache hint may be placed, whether the part is text,
// and whether it already carries a hint.
template <class T>
struct PartOps {
  static bool cacheable(const T &) { return false; }
  static bool text(const T &) { return false; }
  static bool hasCache(const T &) { return false; }
  static T withCache(const T &part, const CacheHint &) { return part; }
};

template <>
struct PartOps<schema::TextPart> {
  static bool cacheable(const schema::TextPart &) { return true; }
  static bool text(const schema::TextPart &) { return true; }
  static bool hasCache(const schema::TextPart &part) { return part.cache.has_value(); }
  static schema::TextPart withCache(const schema::TextPart &part, const CacheHint &hint) {
    auto next = part;
    next.cache = hint;
    return next;
  }
};

template <>
struct PartOps<schema::MediaPart> {
  static bool cacheable(const schema::MediaPart &) { return true; }
  static bool text(const schema::MediaPart &) { return false; }
  static bool hasCache(const schema::MediaPart &part) { return part.cache.has_value(); }
  static schema::MediaPart withCache(const schema::MediaPart &part, const CacheHint &hint) {
    auto next = part;
    next.cache = hint;
    return next;
  }
};

template <>
struct PartOps<schema::ToolCallPart> {
  static bool cacheable(const schema::ToolCallPart &) { return true; }
  static bool text(const schema::ToolCallPart &) { return false; }
  static bool hasCache(const schema::ToolCallPart &part) { return part.cache.has_value(); }
  static schema::ToolCallPart withCache(const schema::ToolCallPart &part, const CacheHint &hint) {
    auto next = part;
    next.cache = hint;
    return next;
  }
};

template <>
struct PartOps<schema::ToolResultPart> {
  static bool cacheable(const schema::ToolResultPart &) { return true; }
  static bool text(const schema::ToolResultPart &) { return false; }
  static bool hasCache(const schema::ToolResultPart &part) { return part.cache.has_value(); }
  static schema::ToolResultPart withCache(const schema::ToolResultPart &part, const CacheHint &hint) {
    auto next = part;
    next.cache = hint;
    return next;
  }
};

template <>
struct PartOps<schema::ReasoningPart> {
  static bool cacheable(const schema::ReasoningPart &) { return true; }
  static bool text(const schema::ReasoningPart &) { return false; }
  static bool hasCache(const schema::ReasoningPart &part) { return part.cache.has_value(); }
  static schema::ReasoningPart withCache(const schema::ReasoningPart &part, const CacheHint &hint) {
    auto next = part;
    next.cache = hint;
    return next;
  }
};

template <class... Ts>
struct PartOps<std::variant<Ts...>> {
  using V = std::variant<Ts...>;
  static bool cacheable(const V &part) {
    return std::visit([](const auto &value) { return PartOps<std::decay_t<decltype(value)>>::cacheable(value); }, part);
  }
  static bool text(const V &part) {
    return std::visit([](const auto &value) { return PartOps<std::decay_t<decltype(value)>>::text(value); }, part);
  }
  static bool hasCache(const V &part) {
    return std::visit([](const auto &value) { return PartOps<std::decay_t<decltype(value)>>::hasCache(value); }, part);
  }
  static V withCache(const V &part, const CacheHint &hint) {
    return std::visit(
        [&](const auto &value) -> V {
          return PartOps<std::decay_t<decltype(value)>>::withCache(value, hint);
        },
        part);
  }
};

template <class Parts, class Predicate>
std::optional<size_t> lastIndexWhere(const Parts &parts, Predicate predicate) {
  for (size_t i = parts.size(); i-- > 0;)
    if (predicate(parts[i])) return i;
  return std::nullopt;
}

template <class Msg>
std::optional<size_t> lastTextIndexIn(const Msg &message) {
  return lastIndexWhere(message.content, [](const auto &part) {
    return PartOps<std::decay_t<decltype(part)>>::text(part);
  });
}

template <class Msg>
std::optional<size_t> lastCacheableIndexIn(const Msg &message) {
  return lastIndexWhere(message.content, [](const auto &part) {
    return PartOps<std::decay_t<decltype(part)>>::cacheable(part);
  });
}

std::optional<size_t> lastTextIndex(const Message &message) {
  return std::visit([](const auto &msg) { return lastTextIndexIn(msg); }, message);
}

std::optional<size_t> lastCacheableIndex(const Message &message) {
  return std::visit([](const auto &msg) { return lastCacheableIndexIn(msg); }, message);
}

size_t contentLength(const Message &message) {
  return std::visit([](const auto &msg) { return msg.content.size(); }, message);
}

bool partCacheableAt(const Message &message, size_t index) {
  return std::visit(
      [index](const auto &msg) {
        return PartOps<std::decay_t<decltype(msg.content[index])>>::cacheable(msg.content[index]);
      },
      message);
}

bool partHasCacheAt(const Message &message, size_t index) {
  return std::visit(
      [index](const auto &msg) {
        return PartOps<std::decay_t<decltype(msg.content[index])>>::hasCache(msg.content[index]);
      },
      message);
}

Message withCacheAt(const Message &message, size_t index, const CacheHint &hint) {
  return std::visit(
      [&](const auto &msg) -> Message {
        auto next = msg;
        next.content[index] =
            PartOps<std::decay_t<decltype(msg.content[index])>>::withCache(msg.content[index], hint);
        return next;
      },
      message);
}

std::optional<size_t> lastIndexOfRole(const std::vector<Message> &messages, std::string_view wanted) {
  for (size_t i = messages.size(); i-- > 0;)
    if (schema::role(messages[i]) == wanted) return i;
  return std::nullopt;
}

bool isMarker(const Message &message) {
  return effort_updates::effortUpdate(message).has_value() || toolsUpdate(message).has_value();
}

struct Budget {
  double remaining = 0;
};

CacheHint makeHint(const std::optional<schema::CacheTTL> &ttl) {
  CacheHint hint{.type = "ephemeral"};
  if (ttl) hint.ttl = *ttl;
  return hint;
}

CachePolicyObject resolve(const CachePolicyObject &automatic, const std::optional<schema::CachePolicy> &policy) {
  if (!policy) return automatic;
  if (const auto *name = std::get_if<std::string>(&*policy)) {
    if (*name == "none") return NONE;
    return automatic;
  }
  const auto &object = std::get<CachePolicyObject>(*policy);
  CachePolicyObject out;
  out.tools = object.tools ? object.tools : automatic.tools;
  out.system = object.system ? object.system : automatic.system;
  out.messages = object.messages ? object.messages : automatic.messages;
  out.ttl = object.ttl;
  return out;
}

bool hasMessagePlacement(const std::optional<Json> &messages) {
  if (!messages) return false;
  return !(messages->is_boolean() && !messages->get<bool>());
}

CachePolicyObject selectPolicy(const Explicit &explicitCache, const std::optional<schema::CachePolicy> &policy) {
  if (!explicitCache) return NONE;
  const CachePolicyObject placed = resolve(AUTO, policy);
  std::optional<std::vector<std::string>> targets;
  if (const auto *anywhere = std::get_if<bool>(&*explicitCache)) {
    if (!*anywhere) return NONE;
  } else {
    targets = std::get<schema::Capabilities::CacheExplicit>(*explicitCache).targets;
  }
  if (!targets) return placed;
  const auto includes = [&](const char *name) {
    return std::find(targets->begin(), targets->end(), name) != targets->end();
  };
  CachePolicyObject out;
  out.tools = includes("tools") ? placed.tools : std::optional<bool>(false);
  out.system = includes("system") ? placed.system : std::optional<bool>(false);
  out.messages = includes("messages") ? placed.messages : std::nullopt;
  return out;
}

std::vector<ToolEntry> markLastTool(const std::vector<ToolEntry> &tools, const CacheHint &hint, Budget &budget) {
  if (tools.empty()) return tools;
  const ToolEntry &target = tools.back();
  if (const auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&target)) {
    auto nested = markLastTool((*space)->tools, hint, budget);
    if (nested == (*space)->tools) return tools;
    auto copy = std::make_shared<schema::ToolNamespace>(**space);
    copy->tools = std::move(nested);
    auto out = tools;
    out.back() = std::move(copy);
    return out;
  }
  const auto &definition = std::get<schema::ToolDefinition>(target);
  if (definition.cache || budget.remaining == 0) return tools;
  budget.remaining -= 1;
  auto out = tools;
  auto next = definition;
  next.cache = hint;
  out.back() = std::move(next);
  return out;
}

double countToolHints(const std::vector<ToolEntry> &tools) {
  double count = 0;
  for (const auto &tool : tools) {
    if (const auto *definition = std::get_if<schema::ToolDefinition>(&tool))
      count += definition->cache ? 1 : 0;
    else
      count += countToolHints(std::get<std::shared_ptr<schema::ToolNamespace>>(tool)->tools);
  }
  return count;
}

std::vector<SystemPart> markSystemBoundaries(const std::vector<SystemPart> &system, const CacheHint &hint,
                                             Budget &budget) {
  if (system.empty()) return system;
  bool changed = false;
  auto next = system;
  for (size_t index = 0; index < system.size(); ++index) {
    auto &part = next[index];
    if ((index != 0 && index != system.size() - 1) || part.cache || budget.remaining == 0) continue;
    budget.remaining -= 1;
    changed = true;
    part.cache = hint;
  }
  return changed ? next : system;
}

std::vector<Message> markMessageAt(const std::vector<Message> &messages, const std::optional<size_t> &index,
                                   const CacheHint &hint, Budget &budget) {
  if (!index || *index >= messages.size()) return messages;
  const Message &target = messages[*index];
  if (contentLength(target) == 0) return messages;
  std::optional<size_t> markAt = lastTextIndex(target);
  if (!markAt) markAt = lastCacheableIndex(target);
  if (!markAt || !partCacheableAt(target, *markAt) || partHasCacheAt(target, *markAt) || budget.remaining == 0)
    return messages;
  budget.remaining -= 1;
  auto result = messages;
  result[*index] = withCacheAt(target, *markAt, hint);
  return result;
}

std::vector<Message> markMessages(const std::vector<Message> &messages, const Json &strategy, const CacheHint &hint,
                                  Budget &budget) {
  if (messages.empty()) return messages;
  if (strategy.is_string()) {
    const auto name = strategy.get<std::string>();
    if (name == "latest-user-message") return markMessageAt(messages, lastIndexOfRole(messages, "user"), hint, budget);
    if (name == "latest-assistant")
      return markMessageAt(messages, lastIndexOfRole(messages, "assistant"), hint, budget);
  }
  size_t start = messages.size();
  auto remaining = static_cast<long long>(strategy.value("tail", 0.0));
  while (remaining > 0 && start > 0) {
    start -= 1;
    if (!isMarker(messages[start])) remaining -= 1;
  }
  auto next = messages;
  for (size_t i = 0; i < messages.size(); ++i)
    if (i >= start && !isMarker(messages[i])) next = markMessageAt(next, i, hint, budget);
  return next;
}

double countHints(const route::Request &request) {
  double count = countToolHints(request.tools);
  for (const auto &part : request.system) count += part.cache ? 1 : 0;
  for (const auto &message : request.messages) {
    std::visit(
        [&](const auto &msg) {
          for (const auto &part : msg.content) {
            using Part = std::decay_t<decltype(part)>;
            if (PartOps<Part>::cacheable(part) && PartOps<Part>::hasCache(part)) count += 1;
          }
        },
        message);
  }
  return count;
}

}  // namespace

std::optional<schema::CacheTTL> requestTTL(const route::Request &request) {
  if (!request.cache) return std::nullopt;
  if (const auto *object = std::get_if<CachePolicyObject>(&*request.cache)) return object->ttl;
  return std::nullopt;
}

Explicit gatewayCache(const std::string &modelID) {
  std::string id = modelID;
  if (!id.empty() && id.front() == '~') id.erase(0, 1);
  if (id.rfind("anthropic/", 0) == 0) return Explicit(true);
  if (id.rfind("qwen/", 0) == 0 || id.rfind("alibaba/qwen", 0) == 0) return Explicit(QWEN);
  return std::nullopt;
}

Explicit explicitCache(const route::Request &request) {
  if (!request.model.language || !request.model.language->capabilities ||
      !request.model.language->capabilities->cache)
    return std::nullopt;
  const auto &cache = *request.model.language->capabilities->cache;
  if (std::holds_alternative<bool>(cache)) return std::nullopt;
  const auto &object = std::get<schema::Capabilities::Cache>(cache);
  if (!object.explicit_) return std::nullopt;
  return object.explicit_;
}

route::Request applyCachePolicy(const route::Request &request) {
  const Explicit explicitCache = cache_policy::explicitCache(request);
  const CachePolicyObject policy = selectPolicy(explicitCache, request.cache);
  if (!policy.tools.value_or(false) && !policy.system.value_or(false) && !hasMessagePlacement(policy.messages))
    return request;

  const CacheHint hint = makeHint(requestTTL(request));
  double cap = 4;
  if (explicitCache && std::holds_alternative<schema::Capabilities::CacheExplicit>(*explicitCache)) {
    const auto &object = std::get<schema::Capabilities::CacheExplicit>(*explicitCache);
    if (object.maxBreakpoints) cap = *object.maxBreakpoints;
  }
  Budget budget{.remaining = std::max(0.0, cap - countHints(request))};
  const auto tools = policy.tools.value_or(false) ? markLastTool(request.tools, hint, budget) : request.tools;
  const auto system = policy.system.value_or(false) ? markSystemBoundaries(request.system, hint, budget)
                                                   : request.system;
  const auto messages = hasMessagePlacement(policy.messages)
                            ? markMessages(request.messages, *policy.messages, hint, budget)
                            : request.messages;
  if (tools == request.tools && system == request.system && messages == request.messages) return request;
  route::Request out = request;
  out.tools = tools;
  out.system = system;
  out.messages = messages;
  return out;
}

bool placesMarkers(const route::Request &request) {
  const auto policy = selectPolicy(explicitCache(request), request.cache);
  return policy.tools.value_or(false) || policy.system.value_or(false) || hasMessagePlacement(policy.messages);
}

}  // namespace lazycode::ai::cache_policy
