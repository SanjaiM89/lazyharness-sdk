#include "protocol/groups/machine.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace lazycode::protocol::groups {

namespace {

std::string lowercase(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string_view header(const Headers &headers, std::string_view name) {
  const auto found = headers.find(std::string(name));
  return found == headers.end() ? std::string_view() : std::string_view(found->second);
}

}  // namespace

bool isWebSocketUpgrade(const std::string &method, const Headers &headers) {
  if (method != "GET") return false;
  if (lowercase(header(headers, "upgrade")) != "websocket") return false;
  const std::string_view connection = header(headers, "connection");
  size_t start = 0;
  while (start <= connection.size()) {
    const size_t comma = connection.find(',', start);
    const std::string_view token =
        connection.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
    const size_t first = token.find_first_not_of(" \t");
    const size_t last = token.find_last_not_of(" \t");
    if (first != std::string_view::npos && lowercase(token.substr(first, last - first + 1)) == "upgrade") return true;
    if (comma == std::string_view::npos) break;
    start = comma + 1;
  }
  return false;
}

bool isMachineLinkUpgrade(const std::string &method, const std::string &url, const Headers &headers) {
  return std::string_view(url).substr(0, url.find('?')) == MACHINE_LINK_PATH && isWebSocketUpgrade(method, headers);
}

}  // namespace lazycode::protocol::groups
