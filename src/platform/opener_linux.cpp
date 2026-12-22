#include "platform/opener_linux.hpp"

#include <spawn.h>

#include <stdexcept>
#include <vector>

extern char **environ;

namespace lazycode::platform {

void LinuxOpener::open(const std::string &target) {
  std::vector<char *> argv;
  std::string program = "xdg-open";
  argv.push_back(program.data());
  argv.push_back(const_cast<char *>(target.c_str()));
  argv.push_back(nullptr);
  pid_t pid = 0;
  const int status = posix_spawnp(&pid, program.c_str(), nullptr, nullptr, argv.data(), environ);
  if (status != 0) throw std::runtime_error("failed to launch xdg-open");
}

}  // namespace lazycode::platform
