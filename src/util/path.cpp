#include "util/path.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <regex>
#include <vector>

#include "util/js_text.hpp"

namespace lazycode::util {
namespace {

bool isSeparator(char value) { return value == '/' || value == '\\'; }

std::string trimTrailingSlashes(std::string_view value) {
  size_t end = value.size();
  while (end > 0 && value[end - 1] == '/') end--;
  return std::string(value.substr(0, end));
}

std::string trimTrailingSeparators(std::string_view value) {
  size_t end = value.size();
  while (end > 0 && isSeparator(value[end - 1])) end--;
  return std::string(value.substr(0, end));
}

std::vector<std::string> splitSeparators(std::string_view value) {
  std::vector<std::string> parts;
  size_t start = 0;
  for (size_t index = 0; index <= value.size(); index++) {
    if (index == value.size() || isSeparator(value[index])) {
      parts.emplace_back(value.substr(start, index - start));
      start = index + 1;
    }
  }
  return parts;
}

bool isDrive(std::string_view value) {
  if (value.size() != 2) return false;
  const char first = value[0];
  const bool letter = (first >= 65 && first <= 90) || (first >= 97 && first <= 122);
  return value[1] == ':' && letter;
}

bool isWindowsPath(std::string_view value) {
  return (value.size() > 1 && value[1] == ':') || value.starts_with("\\\\");
}

bool isLetter(char value) { return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z'); }

bool matchesMachineName(std::string_view value) {
  // /^[a-z][a-z0-9-]{1,62}$/
  if (value.size() < 2 || value.size() > 63) return false;
  if (value[0] < 'a' || value[0] > 'z') return false;
  for (size_t index = 1; index < value.size(); index++) {
    const char c = value[index];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}

bool matchesWorkspaceId(std::string_view value) {
  // /^wrk_[A-Za-z0-9_-]+$/
  if (!value.starts_with("wrk_") || value.size() == 4) return false;
  for (size_t index = 4; index < value.size(); index++) {
    const char c = value[index];
    if (!(isLetter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
  }
  return true;
}

bool startsWithTwoSlashes(std::string_view path) {
  return path.size() >= 2 && (path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/');
}

bool machinePathAccepted(std::string_view path) {
  // /^(?:\/|~(?:$|[\\/])|[A-Za-z]:[\\/])/
  if (path.starts_with("/")) return true;
  if (path.starts_with("~")) {
    if (path.size() == 1) return true;
    return path[1] == '\\' || path[1] == '/';
  }
  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':') return path[2] == '\\' || path[2] == '/';
  return false;
}

bool workspacePathAccepted(std::string_view path) {
  // /^(?:\/|~(?:$|\/))/
  if (path.starts_with("/")) return true;
  if (path.starts_with("~")) return path.size() == 1 || path[1] == '/';
  return false;
}

std::string formEncode(std::string_view value) {
  // URLSearchParams serialization (application/x-www-form-urlencoded).
  constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  for (const char raw : value) {
    const auto c = static_cast<unsigned char>(raw);
    if (c == ' ') {
      out.push_back('+');
    } else if (isLetter(static_cast<char>(c)) || (c >= '0' && c <= '9') || c == '*' || c == '-' || c == '.' || c == '_') {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 0xf]);
    }
  }
  return out;
}

std::string encodeUriComponent(std::string_view value) {
  constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  for (const char raw : value) {
    const auto c = static_cast<unsigned char>(raw);
    const bool unreserved = isLetter(static_cast<char>(c)) || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                            c == '.' || c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')';
    if (unreserved) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 0xf]);
    }
  }
  return out;
}

std::optional<int64_t> safeInteger(std::string_view digits) {
  constexpr int64_t maxSafe = 9007199254740991;
  int64_t value = 0;
  for (const char c : digits) {
    const int digit = c - '0';
    if (value > (maxSafe - digit) / 10) return std::nullopt;
    value = value * 10 + digit;
  }
  return value;
}

std::optional<LineRange> toLineRange(const std::optional<int64_t> &first, const std::optional<int64_t> &second) {
  constexpr int64_t maxLineNumber = 1000000;
  if (!first || !second) return std::nullopt;
  if (*first < 1 || *second < 1 || *first > maxLineNumber || *second > maxLineNumber) return std::nullopt;
  return LineRange{std::min(*first, *second), std::max(*first, *second)};
}

}  // namespace

std::string getFilename(std::string_view path) {
  if (path.empty()) return "";
  const std::string trimmed = trimTrailingSeparators(path);
  int64_t index = -1;
  for (int64_t position = static_cast<int64_t>(trimmed.size()) - 1; position >= 0; position--) {
    if (isSeparator(trimmed[static_cast<size_t>(position)])) {
      index = position;
      break;
    }
  }
  return std::string(trimmed.substr(static_cast<size_t>(index + 1)));
}

std::string getDirectory(std::string_view path) {
  if (path.empty()) return "";
  const std::string trimmed = trimTrailingSeparators(path);
  const std::vector<std::string> parts = splitSeparators(trimmed);
  std::string out;
  for (size_t index = 0; index + 1 < parts.size(); index++) {
    if (index > 0) out += "/";
    out += parts[index];
  }
  return out + "/";
}

std::string getFilenameTruncated(std::string_view path, int64_t maxLength) {
  const std::string filename = getFilename(path);
  if (static_cast<int64_t>(jsLength(filename)) <= maxLength) return filename;
  const int64_t length = static_cast<int64_t>(jsLength(filename));
  int64_t lastDot = -1;
  {
    const std::u16string units = utf8ToUtf16(filename);
    for (int64_t index = length - 1; index >= 0; index--) {
      if (units[static_cast<size_t>(index)] == u'.') {
        lastDot = index;
        break;
      }
    }
  }
  const std::string extension = lastDot <= 0 ? "" : jsSlice(filename, lastDot, length);
  const int64_t available = maxLength - static_cast<int64_t>(jsLength(extension)) - 1;
  if (available <= 0) return jsSlice(filename, 0, maxLength - 1) + "\xE2\x80\xA6";
  return jsSlice(filename, 0, available) + "\xE2\x80\xA6" + extension;
}

std::string truncateMiddle(std::string_view text, int64_t maxLength) {
  if (maxLength <= 0) return "";
  const int64_t length = static_cast<int64_t>(jsLength(text));
  if (length <= maxLength) return std::string(text);
  const int64_t available = maxLength - 1;
  const int64_t start = (available + 1) / 2;
  const int64_t end = available / 2;
  if (end <= 0) return jsSlice(text, 0, start) + "\xE2\x80\xA6";
  return jsSlice(text, 0, start) + "\xE2\x80\xA6" + jsSlice(text, length - end, length);
}

std::string comparablePath(std::string_view path) {
  std::string value(path);
  if (isWindowsPath(path)) {
    for (char &c : value) {
      if (c == '\\') c = '/';
    }
  }
  const std::string trimmed = trimTrailingSlashes(value);
  if (trimmed.empty() && value.starts_with("/")) return "/";
  if (isDrive(trimmed)) return trimmed + "/";
  return trimmed;
}

std::string comparablePathKey(std::string_view path) {
  std::string key = comparablePath(path);
  const bool windowsish = (key.size() >= 3 && isLetter(key[0]) && key[1] == ':' && key[2] == '/') || key.starts_with("//");
  if (!windowsish) return key;
  for (char &c : key) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return key;
}

bool containsDirectory(std::string_view parent, std::string_view child) {
  const std::string root = comparablePathKey(parent);
  const std::string target = comparablePathKey(child);
  if (target == root) return true;
  const std::string prefix = root.ends_with("/") ? root : root + "/";
  return target.starts_with(prefix);
}

bool sameDirectory(std::string_view a, std::string_view b) {
  return containsDirectory(a, b) && containsDirectory(b, a);
}

std::optional<MachinePath> parseMachinePath(std::string_view text) {
  const size_t colon = text.find(':');
  if (colon == std::string_view::npos || colon <= 1) return std::nullopt;
  const std::string machine(text.substr(0, colon));
  const std::string path(text.substr(colon + 1));
  if (machine == "local" || startsWithTwoSlashes(path)) return std::nullopt;
  if (matchesWorkspaceId(machine)) {
    if (!workspacePathAccepted(path)) return std::nullopt;
  } else if (!matchesMachineName(machine) || !machinePathAccepted(path)) {
    return std::nullopt;
  }
  return MachinePath{machine, path};
}

bool isMachinePath(std::string_view text) { return parseMachinePath(text).has_value(); }

std::optional<std::string> machineFileURL(std::string_view server, std::string_view text, std::string_view action) {
  const std::optional<MachinePath> parsed = parseMachinePath(text);
  if (!parsed) return std::nullopt;
  std::string path = parsed->path;
  const bool windows = (path.size() >= 2 && isLetter(path[0]) && path[1] == ':') ||
                       (path.size() >= 2 && path[0] == '~' && path[1] == '\\');
  if (windows) {
    for (char &c : path) {
      if (c == '\\') c = '/';
    }
  }
  size_t end = server.size();
  while (end > 0 && server[end - 1] == '/') end--;
  return std::string(server.substr(0, end)) + "/api/experimental/machine/file/" + std::string(action) + "?path=" +
         formEncode(parsed->machine + ":" + path);
}

std::string encodeFilePath(std::string_view filepath) {
  std::string normalized(filepath);
  for (char &c : normalized) {
    if (c == '\\') c = '/';
  }
  const std::string rooted = (normalized.size() >= 1 && isLetter(normalized[0]) && normalized.size() >= 2 &&
                              normalized[1] == ':')
                                 ? "/" + normalized
                                 : normalized;
  std::vector<std::string> segments;
  size_t start = 0;
  for (size_t index = 0; index <= rooted.size(); index++) {
    if (index == rooted.size() || rooted[index] == '/') {
      segments.push_back(rooted.substr(start, index - start));
      start = index + 1;
    }
  }
  std::string out;
  for (size_t index = 0; index < segments.size(); index++) {
    if (index > 0) out += "/";
    const bool drive = index == 1 && segments[index].size() == 2 && isLetter(segments[index][0]) &&
                       segments[index][1] == ':';
    out += drive ? segments[index] : encodeUriComponent(segments[index]);
  }
  return out;
}

bool isLineRangeHash(std::string_view hash) {
  static const std::regex pattern(R"(^#L(\d+)(?:C\d+)?(?:-L?(\d+)(?:C\d+)?)?$)", std::regex::ECMAScript | std::regex::icase);
  return std::regex_match(hash.begin(), hash.end(), pattern);
}

PathLineSuffix parsePathLineSuffix(std::string_view input) {
  static const std::regex hashSuffix(R"(^(.*?)#L(\d+)(?:C\d+)?(?:-L?(\d+)(?:C\d+)?)?$)",
                                    std::regex::ECMAScript | std::regex::icase);
  static const std::regex colonSuffix(R"(^(.*?):(\d+)(?::\d+)?(?:-(\d+)(?::\d+)?)?:?$)", std::regex::ECMAScript);
  std::smatch match;
  const std::string text(input);
  if (std::regex_match(text, match, hashSuffix)) {
    const auto first = safeInteger(match[2].str());
    const auto second = match[3].matched ? safeInteger(match[3].str()) : first;
    return {match[1].str(), toLineRange(first, second)};
  }
  if (std::regex_match(text, match, colonSuffix)) {
    const std::string prefix = match[1].str();
    const bool driveLike = prefix.size() == 1 ? isLetter(prefix[0]) : (prefix.size() == 2 && isLetter(prefix[0]) && prefix[1] == ':');
    if (!driveLike) {
      const auto first = safeInteger(match[2].str());
      const auto second = match[3].matched ? safeInteger(match[3].str()) : first;
      return {prefix, toLineRange(first, second)};
    }
  }
  return {std::string(input), std::nullopt};
}

}  // namespace lazycode::util
