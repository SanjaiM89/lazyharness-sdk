#include "util/go_models.hpp"

#include <set>

namespace lazycode::util {

bool needsGlobalRegion(const std::string &modelID) {
  static const std::set<std::string> models = {"deepseek-v4-pro", "deepseek-v4-flash", "deepseek-flash"};
  return models.contains(modelID);
}

}  // namespace lazycode::util
