#include "simulation/frontend/semantics.hpp"

#include <utility>

namespace lazycode::simulation::frontend::semantics {

Binder bind(DefinitionFn definition) {
  return [definition = std::move(definition)](Renderable &renderable) mutable {
    renderable.semantics = definition;
  };
}

std::optional<DefinitionFn> read(const Renderable &renderable) { return renderable.semantics; }

}  // namespace lazycode::simulation::frontend::semantics
