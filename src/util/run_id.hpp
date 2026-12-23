#pragma once

#include <string>

namespace lazycode::util {

// A stable per-process run id, generated lazily on first use (workerd forbids
// random values in global scope, so it materializes inside a call).
std::string runID();

}  // namespace lazycode::util
