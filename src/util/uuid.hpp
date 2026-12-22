#pragma once

#include <functional>
#include <string>

namespace lazycode::util {

// Injectable entropy and platform facts so the fallback behaviour is testable.
struct UuidSource {
  std::function<std::string()> randomUUID;  // empty means unavailable
  bool secureContext = true;
  std::function<double()> random;
};

const UuidSource &defaultUuidSource();

std::string uuid();
std::string uuid(const UuidSource &source);

// ECMAScript Number.prototype.toString(16) for non-negative values.
std::string numberToString16(double value);

}  // namespace lazycode::util
