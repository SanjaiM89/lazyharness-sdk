#include "util/run_id.hpp"

#include "util/uuid.hpp"

namespace lazycode::util {

std::string runID() {
  static const std::string generated = uuid().substr(0, 8);
  return generated;
}

}  // namespace lazycode::util
