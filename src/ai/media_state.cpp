#include "ai/media_state.hpp"

#include <stdexcept>

namespace lazycode::ai::media_state {

Handle newState() { return std::make_shared<AssetState>(); }

AssetState &stateOf(const Handle &handle) {
  if (!handle) throw std::logic_error("asset state handle is empty");
  return *handle;
}

}  // namespace lazycode::ai::media_state
