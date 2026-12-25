#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "schema/permission.hpp"

// Runtimes select the host platform by default; the options let callers pass
// what a paired machine reported instead.
namespace lazycode::schema::permission_policy {

// Actions whose resources are file paths.
inline constexpr std::array<std::string_view, 3> pathActions{"external_directory", "read", "edit"};

struct EvaluateOptions {
  // Whether unprefixed and `local:` file paths in the current Location ignore
  // case by default.
  std::optional<bool> caseInsensitive;
  // Whether file paths on a paired machine ignore case by default, when known
  // from its worker's hello.
  std::function<std::optional<bool>(const std::string &)> machineCaseInsensitive;
};

// macOS and Windows volumes ignore case by default, so `.OPENCODE/x` opens
// `.opencode/x`; rules for file paths must match it too.
bool ignoresCase(const std::string &action, const std::optional<std::string> &resource = std::nullopt,
                 const EvaluateOptions &options = {});

// True when `pattern` matches every possible string under Wildcard.match:
// one or more `*`, optionally followed by trailing ` *` (which compiles to
// `( .*)?`).
bool isUniversalPattern(std::string_view pattern);

// Actions only an allow rule naming them grants, such as one saved by "Allow
// always". A blanket allow, like `"permission": "allow"`, asks for them
// instead; a deny or ask by any pattern still applies.
inline constexpr std::string_view explicitAction = "artifact_publish";

// Composable permission policy separating two distinct semantics:
// - `override`: ordered last-match-wins layers (defaults -> agent -> session)
// - `fallback`: ask-settling layers (e.g. saved approvals), never overrides
//   `deny` or `allow`
struct Policy {
  enum class Tag { rules, override, fallback };
  Tag tag = Tag::rules;
  permission::Ruleset rules;
  // `override` base, or the primary policy of `fallback`.
  std::shared_ptr<const Policy> base;
  // `fallback` secondary policy.
  std::shared_ptr<const Policy> secondary;
};

Policy empty();
Policy fromRules(const std::vector<permission::Ruleset> &rulesets = {});

// Last-match-wins layer on top of `base`.
Policy overrideWith(const Policy &base, const std::vector<permission::Ruleset> &rulesets = {});

// Settles `ask` results using `secondary`; `deny` and `allow` from `base` are
// preserved unchanged.
Policy fallback(const Policy &base, const Policy &secondary);

permission::Rule evaluate(const Policy &policy, const std::string &action, const std::string &resource,
                          const EvaluateOptions &options = {});

// Combines resource evaluations under the effect lattice
// (`deny > ask > allow`).
permission::Effect evaluateAll(const Policy &policy, const std::string &action,
                               const std::vector<std::string> &resources, const EvaluateOptions &options = {});

// Sound over-approximation of effects `evaluate(policy, action, r)` can return
// for any resource `r`. Every concrete `evaluate` outcome is guaranteed to be
// a member of the returned set.
std::set<permission::Effect> reachableEffects(const Policy &policy, const std::string &action);

// Sound whole-action denial check: true only when every resource for `action`
// is guaranteed `deny`. Narrow denies never undo a blanket deny and never
// wholly deny an otherwise reachable action.
bool isActionDenied(const Policy &policy, const std::string &action);

// Sound check for whether any resource of `action` can evaluate to `deny`.
bool hasDeny(const Policy &policy, const std::string &action);

// Diagnostic list of rules matching `action` for error reporting
// (`BlockedError.rules`).
permission::Ruleset relevant(const Policy &policy, const std::string &action);

// Live non-universal rules matching `action` that have not been superseded by
// a later universal rule. Used to preserve scoped `ask`/`deny` constraints
// without resurrecting overridden rules.
permission::Ruleset scopedRules(const Policy &policy, const std::string &action);

}  // namespace lazycode::schema::permission_policy
