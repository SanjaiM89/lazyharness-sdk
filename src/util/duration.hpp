#pragma once

#include <string>

namespace lazycode::util {

// Compact elapsed time, e.g. "850ms", "12.4s", "3m 5s", "2h 10m" or "1d 4h".
std::string duration(double input);

}  // namespace lazycode::util
