#pragma once

#include <functional>
#include <optional>
#include <string>

namespace lazycode::simulation::frontend::semantics {

// Semantic renderables expose a stable definition for ui.state and
// ui.snapshot. Hierarchy and element handles come from the live render tree,
// so the definition omits id, element and parent.
struct Definition {
  std::optional<std::string> instance;
  std::string role;
  std::optional<std::string> label;
  std::optional<bool> focused;
  std::optional<bool> selected;
  std::optional<bool> expanded;
  std::optional<bool> disabled;

  bool operator==(const Definition &) const = default;
};

using DefinitionFn = std::function<Definition()>;

// The renderable-side slot bound by `bind`; a port of the symbol-keyed
// property whose descriptor is configurable, so later bindings replace it.
struct Renderable {
  std::optional<DefinitionFn> semantics;
};

using Binder = std::function<void(Renderable &)>;

Binder bind(DefinitionFn definition);
std::optional<DefinitionFn> read(const Renderable &renderable);

}  // namespace lazycode::simulation::frontend::semantics
