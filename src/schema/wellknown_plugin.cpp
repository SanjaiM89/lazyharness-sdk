#include "schema/wellknown_plugin.hpp"

#include <cctype>
#include <stdexcept>

namespace lazycode::schema::wellknown_plugin {

namespace {

std::string asciiLower(std::string value) {
  for (char &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return value;
}

}  // namespace

std::string originHostname(const std::string &origin) {
  const auto schemeEnd = origin.find("://");
  if (schemeEnd == std::string::npos || schemeEnd == 0)
    throw std::invalid_argument("Invalid URL: " + origin);
  const std::size_t authorityStart = schemeEnd + 3;
  const auto authorityEnd = origin.find_first_of("/?#", authorityStart);
  std::string authority = origin.substr(
      authorityStart, authorityEnd == std::string::npos ? std::string::npos : authorityEnd - authorityStart);
  const auto at = authority.rfind('@');
  if (at != std::string::npos) authority = authority.substr(at + 1);
  if (authority.empty()) throw std::invalid_argument("Invalid URL: " + origin);

  // WHATWG URL hostname keeps IPv6 brackets but drops the port.
  if (authority.front() == '[') {
    const auto close = authority.find(']');
    if (close == std::string::npos) throw std::invalid_argument("Invalid URL: " + origin);
    return asciiLower(authority.substr(0, close + 1));
  }
  const auto colon = authority.find(':');
  if (colon != std::string::npos) authority = authority.substr(0, colon);
  if (authority.empty()) throw std::invalid_argument("Invalid URL: " + origin);
  return asciiLower(authority);
}

std::vector<std::string> apply(const std::vector<Entry> &entries, Editor &editor) {
  std::vector<std::string> updated;
  for (const auto &entry : entries) {
    if (!entry.auth) continue;
    const std::string hostname = originHostname(entry.origin);
    if (editor.update) {
      editor.update(entry.integrationID, [&](Integration &integration) { integration.name = hostname; });
    }
    if (editor.methodUpdate) {
      editor.methodUpdate(MethodUpdate{
          entry.integrationID,
          Method{"login", "command", "Log in", entry.auth->command},
      });
    }
    updated.push_back(entry.integrationID);
  }
  return updated;
}

}  // namespace lazycode::schema::wellknown_plugin
