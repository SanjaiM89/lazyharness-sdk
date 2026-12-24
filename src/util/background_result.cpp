#include "util/background_result.hpp"

namespace lazycode::util::background_result {

std::string render(const std::string &attributes, const std::string &body) {
  return "<background-result " + attributes + ">\n" + body + "\n</background-result>";
}

}  // namespace lazycode::util::background_result
