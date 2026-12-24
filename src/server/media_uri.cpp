#include "server/media_uri.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace lazycode::server {

bool wantsMediaRefs(const std::map<std::string, std::string> &headers) {
  const auto found = headers.find(CAPABILITIES_HEADER);
  if (found == headers.end()) return false;
  std::string_view rest = found->second;
  while (!rest.empty()) {
    const auto comma = rest.find(',');
    std::string_view token = comma == std::string_view::npos ? rest : rest.substr(0, comma);
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front()))) token.remove_prefix(1);
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back()))) token.remove_suffix(1);
    std::string lowered;
    lowered.reserve(token.size());
    for (char c : token) lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (lowered == MEDIA_URI_CAPABILITY) return true;
    if (comma == std::string_view::npos) break;
    rest.remove_prefix(comma + 1);
  }
  return false;
}

}  // namespace lazycode::server
