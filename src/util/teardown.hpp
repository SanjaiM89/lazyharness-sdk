#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lazycode::util::teardown {

struct Pending {
  std::string label;
  int64_t ms;
};

// Records pending work; call the returned function once it settles.
std::function<void()> track(const std::string &label);

// Pending work, oldest first, with how long each has been pending.
std::vector<Pending> pending(int64_t now = -1);

}  // namespace lazycode::util::teardown
