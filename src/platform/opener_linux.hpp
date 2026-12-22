#pragma once

#include <string>

#include "util/open.hpp"

namespace lazycode::platform {

// Linux implementation backed by xdg-open.
class LinuxOpener : public util::Opener {
 public:
  void open(const std::string &target) override;
};

}  // namespace lazycode::platform
