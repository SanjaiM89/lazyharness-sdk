#include "util/which.hpp"

#include <cstdlib>
#include <filesystem>
#include <string_view>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace lazycode::util::which {

namespace {

std::optional<std::string> envValue(const std::map<std::string, std::string> *env, const char *name) {
  if (env) {
    const auto found = env->find(name);
    if (found != env->end()) return found->second;
    return std::nullopt;
  }
  const char *value = std::getenv(name);
  if (!value) return std::nullopt;
  return std::string(value);
}

bool isExecutableFile(const std::string &file) {
  std::error_code ignored;
  const auto status = std::filesystem::status(file, ignored);
  if (ignored || !std::filesystem::is_regular_file(status)) return false;
#if !defined(_WIN32)
  return ::access(file.c_str(), X_OK) == 0;
#else
  return true;
#endif
}

}  // namespace

std::optional<std::string> which(const std::string &cmd,
                                 const std::map<std::string, std::string> *env,
                                 const std::optional<std::string> &bin) {
  auto base = envValue(env, "PATH");
  if (!base) base = envValue(env, "Path");
  std::string search;
  if (base && !base->empty() && bin) {
    search = *base + ":" + *bin;
  } else if (base) {
    search = *base;
  } else if (bin) {
    search = *bin;
  }
  if (search.empty()) return std::nullopt;
  if (cmd.find('/') != std::string::npos) {
    return isExecutableFile(cmd) ? std::optional<std::string>(cmd) : std::nullopt;
  }
  std::size_t start = 0;
  while (start <= search.size()) {
    const std::size_t end = search.find(':', start);
    const std::string dir = search.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (!dir.empty()) {
      std::string candidate = dir.back() == '/' ? dir + cmd : dir + "/" + cmd;
      if (isExecutableFile(candidate)) return candidate;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return std::nullopt;
}

}  // namespace lazycode::util::which
