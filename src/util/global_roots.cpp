#include "util/global_roots.hpp"

#include <cstdlib>
#include <stdexcept>

namespace lazycode::util {
namespace {

std::optional<std::string> envValue(const char *name) {
  const char *value = std::getenv(name);
  if (!value || value[0] == '\0') return std::nullopt;
  return std::string(value);
}

std::string join(const std::string &base, const std::string &part) {
  if (base.empty()) return part;
  if (base.back() == '/') return base + part;
  return base + "/" + part;
}

std::string xdgOr(const std::optional<std::string> &override, const std::string &home, const std::string &fallback,
                  const char *name) {
  if (override && !override->empty()) return *override;
  if (!home.empty()) return join(home, fallback);
  throw std::runtime_error(std::string(name) + " is unavailable: no home directory");
}

}  // namespace

GlobalEnv processEnv() {
  GlobalEnv env;
  env.dataHome = envValue("XDG_DATA_HOME");
  env.cacheHome = envValue("XDG_CACHE_HOME");
  env.configHome = envValue("XDG_CONFIG_HOME");
  env.stateHome = envValue("XDG_STATE_HOME");
  const char *home = std::getenv("HOME");
  env.home = home ? home : "";
  const char *tmp = std::getenv("TMPDIR");
  env.tmpdir = tmp && tmp[0] ? tmp : "/tmp";
  return env;
}

GlobalRoots roots(const std::string &app, const GlobalEnv &env) {
  const std::string data = xdgOr(env.dataHome, env.home, ".local/share", "XDG_DATA_HOME");
  const std::string cache = xdgOr(env.cacheHome, env.home, ".cache", "XDG_CACHE_HOME");
  const std::string config = xdgOr(env.configHome, env.home, ".config", "XDG_CONFIG_HOME");
  const std::string state = xdgOr(env.stateHome, env.home, ".local/state", "XDG_STATE_HOME");
  return {join(data, app), join(cache, app), join(config, app), join(state, app), join(env.tmpdir, app)};
}

}  // namespace lazycode::util
