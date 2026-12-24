#pragma once

#include <optional>
#include <string>

namespace lazycode::util::oauth_page {

struct CallbackPageOptions {
  std::optional<std::string> provider;
  bool autoClose = true;
};

struct BootstrapOptions {
  std::string tokenPath;
  std::optional<std::string> provider;
};

std::string success(const CallbackPageOptions &options = {});
std::string error(const std::string &detail, const CallbackPageOptions &options = {});
std::string cancelled(const CallbackPageOptions &options = {});
std::string bootstrap(const BootstrapOptions &options);

}  // namespace lazycode::util::oauth_page
