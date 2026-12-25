#include "schema/permission_policy.hpp"

#include <regex>
#include <utility>

#include "schema/builtins_instructions.hpp"
#include "schema/machine.hpp"
#include "schema/workspace_id.hpp"
#include "util/wildcard.hpp"

namespace lazycode::schema::permission_policy {

namespace {

bool isPathAction(std::string_view action) {
  for (const auto item : pathActions) {
    if (item == action) return true;
  }
  return false;
}

bool hostIgnoresCase() {
  const std::string platform = builtins_instructions::platformName();
  return platform == "darwin" || platform == "win32";
}

const std::regex &windowsRest() {
  static const std::regex pattern(R"(^(?:[A-Za-z]:[\\/]|//|\\\\))");
  return pattern;
}

const std::regex &machineRest() {
  // /^(?:\/(?!\/)|~|[A-Za-z]:[\\/]|\\|\*$)/
  static const std::regex pattern(R"(^(?:/(?!/)|~|[A-Za-z]:[\\/]|\\|\*$))");
  return pattern;
}

bool matches(const std::regex &pattern, const std::string &text) { return std::regex_search(text, pattern); }

bool isUniversal(const std::string &pattern) {
  static const std::regex regex(R"(^\*+(?: \*)?$)");
  return std::regex_search(pattern, regex);
}

bool matchesAction(const permission::Rule &rule, const std::string &action) {
  if (rule.effect == permission::Effect::allow && rule.action != action && action == explicitAction) return false;
  return util::wildcard::match(action, rule.action);
}

std::optional<permission::Rule> matchLast(const permission::Ruleset &rules, const std::string &action,
                                          const std::string &resource, const EvaluateOptions &options) {
  const bool ignoreCase = ignoresCase(action, resource, options);
  for (auto it = rules.rbegin(); it != rules.rend(); ++it) {
    if (matchesAction(*it, action) && util::wildcard::match(resource, it->resource, ignoreCase)) return *it;
  }
  return std::nullopt;
}

std::optional<permission::Rule> evaluateRule(const Policy &policy, const std::string &action,
                                             const std::string &resource, const EvaluateOptions &options) {
  switch (policy.tag) {
    case Policy::Tag::rules:
      return matchLast(policy.rules, action, resource, options);
    case Policy::Tag::override: {
      auto next = matchLast(policy.rules, action, resource, options);
      if (next) return next;
      return policy.base ? evaluateRule(*policy.base, action, resource, options) : std::nullopt;
    }
    case Policy::Tag::fallback: {
      const std::optional<permission::Rule> primary =
          policy.base ? evaluateRule(*policy.base, action, resource, options) : std::nullopt;
      if (primary && primary->effect != permission::Effect::ask) return primary;
      const std::optional<permission::Rule> secondary =
          policy.secondary ? evaluateRule(*policy.secondary, action, resource, options) : std::nullopt;
      return secondary ? secondary : primary;
    }
  }
  return std::nullopt;
}

bool isEmpty(const Policy &policy) { return policy.tag == Policy::Tag::rules && policy.rules.empty(); }

std::set<permission::Effect> foldReachable(std::set<permission::Effect> initial, const permission::Ruleset &rules,
                                           const std::string &action) {
  for (const auto &rule : rules) {
    if (!matchesAction(rule, action)) continue;
    if (isUniversal(rule.resource)) {
      initial.clear();
      initial.insert(rule.effect);
      continue;
    }
    initial.insert(rule.effect);
  }
  return initial;
}

permission::Ruleset liveScoped(permission::Ruleset initial, const permission::Ruleset &rules,
                               const std::string &action) {
  permission::Ruleset acc = std::move(initial);
  for (const auto &rule : rules) {
    if (!matchesAction(rule, action)) continue;
    if (isUniversal(rule.resource)) {
      acc.clear();
      continue;
    }
    acc.push_back(rule);
  }
  return acc;
}

permission::Ruleset scopedImpl(const Policy &policy, const std::string &action) {
  switch (policy.tag) {
    case Policy::Tag::rules:
      return liveScoped({}, policy.rules, action);
    case Policy::Tag::override: {
      permission::Ruleset base = policy.base ? scopedImpl(*policy.base, action) : permission::Ruleset{};
      return liveScoped(std::move(base), policy.rules, action);
    }
    case Policy::Tag::fallback: {
      const permission::Ruleset base = policy.base ? scopedImpl(*policy.base, action) : permission::Ruleset{};
      const bool canAsk = policy.base && reachableEffects(*policy.base, action).contains(permission::Effect::ask);
      if (!canAsk) return base;
      permission::Ruleset result =
          policy.secondary ? scopedImpl(*policy.secondary, action) : permission::Ruleset{};
      result.insert(result.end(), base.begin(), base.end());
      return result;
    }
  }
  return {};
}

permission::Ruleset relevantImpl(const Policy &policy, const std::string &action) {
  switch (policy.tag) {
    case Policy::Tag::rules: {
      permission::Ruleset result;
      for (const auto &rule : policy.rules) {
        if (matchesAction(rule, action)) result.push_back(rule);
      }
      return result;
    }
    case Policy::Tag::override: {
      permission::Ruleset result = policy.base ? relevantImpl(*policy.base, action) : permission::Ruleset{};
      for (const auto &rule : policy.rules) {
        if (matchesAction(rule, action)) result.push_back(rule);
      }
      return result;
    }
    case Policy::Tag::fallback: {
      const permission::Ruleset base = policy.base ? relevantImpl(*policy.base, action) : permission::Ruleset{};
      const bool canAsk = policy.base && reachableEffects(*policy.base, action).contains(permission::Effect::ask);
      if (!canAsk) return base;
      permission::Ruleset result =
          policy.secondary ? relevantImpl(*policy.secondary, action) : permission::Ruleset{};
      result.insert(result.end(), base.begin(), base.end());
      return result;
    }
  }
  return {};
}

}  // namespace

bool ignoresCase(const std::string &action, const std::optional<std::string> &resource,
                 const EvaluateOptions &options) {
  if (!isPathAction(action)) return builtins_instructions::platformName() == "win32";
  if (resource) {
    const std::string &value = *resource;
    // Windows paths ignore case on any host: local server paths (`C:/…`,
    // `//server/…`, `\\server\…`), machine/local-prefixed paths
    // (`win:C:/…`, `win:\\server\…`, `win://server/…`, `local:C:/…`), and
    // `wrk_…:C:/…`.
    if (matches(windowsRest(), value)) return true;
    const size_t colon = value.find(':');
    if (colon != std::string::npos && colon > 1) {
      const std::string prefix = value.substr(0, colon);
      const std::string rest = value.substr(colon + 1);
      const bool machineName = machine::isValidName(prefix);
      const bool workspaceID = workspace_id::isValid(prefix);
      if ((prefix == "local" || machineName || workspaceID) && matches(windowsRest(), rest)) return true;
      // POSIX workspace sandboxes (`wrk_…:/…`, after `windowsRest` handled
      // `wrk_…:C:/…`) are case-sensitive on every host.
      if (workspaceID) return false;
      if (machineName && matches(machineRest(), rest)) {
        if (options.machineCaseInsensitive) {
          const std::optional<bool> reported = options.machineCaseInsensitive(prefix);
          if (reported) return *reported;
        }
        if (options.caseInsensitive) return *options.caseInsensitive;
        return hostIgnoresCase();
      }
    }
  }
  if (options.caseInsensitive) return *options.caseInsensitive;
  return hostIgnoresCase();
}

bool isUniversalPattern(std::string_view pattern) { return isUniversal(std::string(pattern)); }

Policy empty() { return fromRules({}); }

Policy fromRules(const std::vector<permission::Ruleset> &rulesets) {
  Policy policy;
  policy.tag = Policy::Tag::rules;
  for (const auto &ruleset : rulesets) {
    policy.rules.insert(policy.rules.end(), ruleset.begin(), ruleset.end());
  }
  return policy;
}

Policy overrideWith(const Policy &base, const std::vector<permission::Ruleset> &rulesets) {
  permission::Ruleset next;
  for (const auto &ruleset : rulesets) next.insert(next.end(), ruleset.begin(), ruleset.end());
  if (next.empty()) return base;
  if (base.tag == Policy::Tag::rules) {
    Policy merged;
    merged.tag = Policy::Tag::rules;
    merged.rules = base.rules;
    merged.rules.insert(merged.rules.end(), next.begin(), next.end());
    return merged;
  }
  Policy policy;
  policy.tag = Policy::Tag::override;
  policy.rules = std::move(next);
  policy.base = std::make_shared<const Policy>(base);
  return policy;
}

Policy fallback(const Policy &base, const Policy &secondary) {
  if (isEmpty(base)) return secondary;
  if (isEmpty(secondary)) return base;
  Policy policy;
  policy.tag = Policy::Tag::fallback;
  policy.base = std::make_shared<const Policy>(base);
  policy.secondary = std::make_shared<const Policy>(secondary);
  return policy;
}

permission::Rule evaluate(const Policy &policy, const std::string &action, const std::string &resource,
                          const EvaluateOptions &options) {
  if (const auto found = evaluateRule(policy, action, resource, options)) return *found;
  return permission::Rule{.action = action, .resource = "*", .effect = permission::Effect::ask};
}

permission::Effect evaluateAll(const Policy &policy, const std::string &action,
                               const std::vector<std::string> &resources, const EvaluateOptions &options) {
  bool ask = false;
  for (const auto &resource : resources) {
    const permission::Effect effect = evaluate(policy, action, resource, options).effect;
    if (effect == permission::Effect::deny) return permission::Effect::deny;
    if (effect == permission::Effect::ask) ask = true;
  }
  return ask ? permission::Effect::ask : permission::Effect::allow;
}

std::set<permission::Effect> reachableEffects(const Policy &policy, const std::string &action) {
  switch (policy.tag) {
    case Policy::Tag::rules:
      return foldReachable({permission::Effect::ask}, policy.rules, action);
    case Policy::Tag::override: {
      std::set<permission::Effect> base =
          policy.base ? reachableEffects(*policy.base, action)
                      : std::set<permission::Effect>{permission::Effect::ask};
      return foldReachable(std::move(base), policy.rules, action);
    }
    case Policy::Tag::fallback: {
      const std::set<permission::Effect> base =
          policy.base ? reachableEffects(*policy.base, action) : std::set<permission::Effect>{permission::Effect::ask};
      if (!base.contains(permission::Effect::ask)) return base;
      std::set<permission::Effect> result = base;
      result.erase(permission::Effect::ask);
      const std::set<permission::Effect> secondary =
          policy.secondary ? reachableEffects(*policy.secondary, action) : std::set<permission::Effect>{};
      result.insert(secondary.begin(), secondary.end());
      return result;
    }
  }
  return {};
}

bool isActionDenied(const Policy &policy, const std::string &action) {
  const auto effects = reachableEffects(policy, action);
  return effects.size() == 1 && effects.contains(permission::Effect::deny);
}

bool hasDeny(const Policy &policy, const std::string &action) {
  return reachableEffects(policy, action).contains(permission::Effect::deny);
}

permission::Ruleset relevant(const Policy &policy, const std::string &action) { return relevantImpl(policy, action); }

permission::Ruleset scopedRules(const Policy &policy, const std::string &action) { return scopedImpl(policy, action); }

}  // namespace lazycode::schema::permission_policy
