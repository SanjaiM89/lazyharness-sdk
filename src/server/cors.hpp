#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lazycode::server {

struct CorsOptions {
  std::optional<std::vector<std::string>> cors;
};

bool isAllowedCorsOrigin(const std::optional<std::string> &input,
                         const CorsOptions &opts = {});
bool isAllowedRequestOrigin(const std::optional<std::string> &input,
                            const std::optional<std::string> &host,
                            const CorsOptions &opts = {});

}  // namespace lazycode::server
