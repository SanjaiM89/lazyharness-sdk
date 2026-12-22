#include "util/open.hpp"

#include <cctype>
#include <stdexcept>

namespace lazycode::util {
namespace {

bool isSchemeStart(char value) { return std::isalpha(static_cast<unsigned char>(value)) != 0; }
bool isSchemeChar(char value) {
  return std::isalnum(static_cast<unsigned char>(value)) != 0 || value == '+' || value == '-' || value == '.';
}

std::string lower(std::string value) {
  for (char &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return value;
}

std::string trimmed(const std::string &value) {
  size_t start = 0;
  size_t end = value.size();
  while (start < end && static_cast<unsigned char>(value[start]) <= 0x20) start++;
  while (end > start && static_cast<unsigned char>(value[end - 1]) <= 0x20) end--;
  return value.substr(start, end - start);
}

}  // namespace

std::string canonicalUrl(const std::string &input) {
  const std::string text = trimmed(input);
  const size_t colon = text.find(':');
  if (colon == std::string::npos || colon == 0 || !isSchemeStart(text[0])) throw std::invalid_argument("invalid URL");
  for (size_t index = 1; index < colon; index++) {
    if (!isSchemeChar(text[index])) throw std::invalid_argument("invalid URL");
  }
  const std::string scheme = lower(text.substr(0, colon));
  std::string rest = text.substr(colon + 1);
  if (scheme == "http" || scheme == "https") {
    if (rest.starts_with("//")) rest = rest.substr(2);
    size_t authorityEnd = rest.find_first_of("/?#");
    std::string authority = rest.substr(0, authorityEnd);
    const std::string path =
        authorityEnd == std::string::npos ? "" : rest.substr(authorityEnd);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);
    if (authority.empty()) throw std::invalid_argument("invalid URL");
    std::string normalizedPath = path;
    if (normalizedPath.starts_with("?")) normalizedPath = "/" + normalizedPath;
    if (normalizedPath.empty()) normalizedPath = "/";
    return scheme + "://" + lower(authority) + normalizedPath;
  }
  return scheme + ":" + rest;
}

void openUrl(const std::string &input, Opener &opener) {
  std::string url;
  try {
    url = canonicalUrl(input);
  } catch (const std::invalid_argument &) {
    throw std::invalid_argument("Only http and https links can be opened in the browser: " + input);
  }
  if (!url.starts_with("http:") && !url.starts_with("https:")) {
    throw std::invalid_argument("Only http and https links can be opened in the browser: " + input);
  }
  opener.open(url);
}

void openPath(const std::string &path, Opener &opener) { opener.open(path); }

}  // namespace lazycode::util
