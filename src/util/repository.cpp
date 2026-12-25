#include "util/repository.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <sstream>

namespace lazycode::util::repository {

namespace {

bool isAsciiSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string trim(const std::string &value) {
  size_t start = 0;
  while (start < value.size() && isAsciiSpace(value[start])) ++start;
  size_t end = value.size();
  while (end > start && isAsciiSpace(value[end - 1])) --end;
  return value.substr(start, end - start);
}

bool startsWith(const std::string &value, const std::string &prefix) {
  return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

std::string trimGitSuffix(std::string value) {
  if (value.size() >= 4 && value.compare(value.size() - 4, 4, ".git") == 0) {
    value.erase(value.size() - 4);
  }
  return value;
}

std::vector<std::string> split(const std::string &value, char delimiter) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    const size_t position = value.find(delimiter, start);
    if (position == std::string::npos) {
      out.push_back(value.substr(start));
      break;
    }
    out.push_back(value.substr(start, position - start));
    start = position + 1;
  }
  return out;
}

std::vector<std::string> parts(const std::string &input) {
  std::vector<std::string> out;
  for (const std::string &raw : split(input, '/')) {
    const std::string item = trimGitSuffix(trim(raw));
    if (!item.empty()) out.push_back(item);
  }
  return out;
}

bool safeSegment(const std::string &input) {
  if (input.empty() || input == "." || input == "..") return false;
  for (char c : input) {
    if (c == ':' || c == '/' || c == '\\' || isAsciiSpace(c)) return false;
  }
  return true;
}

bool safeHost(const std::string &input) {
  if (input.empty() || input.front() == '-') return false;
  for (const std::string &part : split(input, ':')) {
    if (!safeSegment(part)) return false;
  }
  return true;
}

bool hostLike(const std::string &input) {
  return input.find('.') != std::string::npos || input.find(':') != std::string::npos ||
         input == "localhost";
}

std::string lowerAscii(std::string value) {
  for (char &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return value;
}

std::string percentDecode(const std::string &value) {
  std::string out;
  out.reserve(value.size());
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '%' && index + 2 < value.size() &&
        std::isxdigit(static_cast<unsigned char>(value[index + 1])) != 0 &&
        std::isxdigit(static_cast<unsigned char>(value[index + 2])) != 0) {
      const std::string hex = value.substr(index + 1, 2);
      out.push_back(static_cast<char>(std::stoi(hex, nullptr, 16)));
      index += 2;
    } else {
      out.push_back(value[index]);
    }
  }
  return out;
}

std::string encodeURIComponent(const std::string &value) {
  static const char *hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : value) {
    const bool keep = std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '!' ||
                      c == '~' || c == '*' || c == '\'' || c == '(' || c == ')';
    if (keep) {
      out.push_back(static_cast<char>(c));
      continue;
    }
    out.push_back('%');
    out.push_back(hex[c >> 4]);
    out.push_back(hex[c & 0x0f]);
  }
  return out;
}

std::string normalizeInput(std::string input) {
  input = trim(input);
  if (startsWith(input, "git+")) input.erase(0, 4);
  const size_t hash = input.find('#');
  if (hash != std::string::npos) input.erase(hash);
  while (!input.empty() && input.back() == '/') input.pop_back();
  return input;
}

std::string githubRemote(const std::string &pathname) {
  const char *base = std::getenv("OPENCODE_REPO_CLONE_GITHUB_BASE_URL");
  if (base == nullptr || base[0] == '\0') return "https://github.com/" + pathname + ".git";
  std::string prefix = base;
  if (!prefix.empty() && prefix.back() != '/') prefix.push_back('/');
  return prefix + pathname + ".git";
}

std::optional<Reference> buildRemote(const std::string &hostInput,
                                     std::vector<std::string> segments,
                                     const std::optional<std::string> &remote,
                                     const std::optional<std::string> &protocol) {
  std::vector<std::string> cleaned;
  for (std::string segment : segments) {
    segment = trimGitSuffix(std::move(segment));
    if (!segment.empty()) cleaned.push_back(std::move(segment));
  }
  if (!safeHost(hostInput) || cleaned.empty()) return std::nullopt;
  for (const std::string &segment : cleaned) {
    if (!safeSegment(segment)) return std::nullopt;
  }
  const std::string repositoryPath = [&cleaned]() {
    std::string out;
    for (const std::string &segment : cleaned) {
      if (!out.empty()) out.push_back('/');
      out += segment;
    }
    return out;
  }();
  const std::string host = lowerAscii(hostInput);
  Reference reference;
  reference.host = host;
  reference.path = repositoryPath;
  reference.segments = std::move(cleaned);
  reference.repo = reference.segments.back();
  reference.remote = remote ? *remote
                            : (host == "github.com" ? githubRemote(repositoryPath)
                                                    : "https://" + host + "/" + repositoryPath + ".git");
  reference.label = host == "github.com" && reference.segments.size() == 2
                        ? repositoryPath
                        : host + "/" + repositoryPath;
  reference.protocol = protocol;
  return reference;
}

std::optional<Reference> buildFile(const std::string &remote, const std::string &rawPath) {
  std::string decoded = percentDecode(rawPath);
  if (decoded.empty()) return std::nullopt;
  std::filesystem::path filePath = std::filesystem::path(decoded).lexically_normal();
  std::string normalized = filePath.string();
  if (normalized.empty()) return std::nullopt;
  std::vector<std::string> segments;
  for (std::string segment : split(normalized, '/')) {
    if (segment.empty()) continue;
    while (!segment.empty() && segment.back() == ':') segment.pop_back();
    segments.push_back(std::move(segment));
  }
  if (segments.empty()) return std::nullopt;
  Reference reference;
  reference.host = "file";
  reference.path = normalized;
  reference.segments = segments;
  reference.repo = trimGitSuffix(segments.back());
  reference.remote = remote;
  reference.label = normalized;
  reference.protocol = "file:";
  return reference;
}

struct Url {
  std::string protocol;
  std::string host;
  std::string pathname;
};

std::optional<Url> parseUrl(const std::string &input) {
  const size_t marker = input.find("://");
  if (marker == std::string::npos || marker == 0) return std::nullopt;
  const std::string scheme = lowerAscii(input.substr(0, marker));
  for (char c : scheme) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '+' || c == '-' || c == '.')) {
      return std::nullopt;
    }
  }
  std::string rest = input.substr(marker + 3);
  const size_t authorityEnd = rest.find_first_of("/?#");
  const std::string authority = rest.substr(0, authorityEnd);
  std::string path = authorityEnd == std::string::npos ? std::string() : rest.substr(authorityEnd);
  const size_t query = path.find_first_of("?#");
  if (query != std::string::npos) path.erase(query);
  std::string host = authority;
  const size_t at = host.rfind('@');
  if (at != std::string::npos) host.erase(0, at + 1);
  host = percentDecode(host);
  host = lowerAscii(host);
  if (scheme != "file" && host.empty()) return std::nullopt;
  if (scheme == "file" && !host.empty() && host != "localhost") return std::nullopt;
  Url url;
  url.protocol = scheme + ":";
  url.host = host;
  url.pathname = path;
  return url;
}

}  // namespace

std::optional<Reference> parse(const std::string &input) {
  const std::string cleaned = normalizeInput(input);
  if (cleaned.empty()) return std::nullopt;

  if (startsWith(cleaned, "github:")) {
    const std::string remainder = cleaned.substr(7);
    const size_t slash = remainder.find('/');
    if (slash != std::string::npos && slash > 0 && slash + 1 < remainder.size() &&
        remainder.find('/', slash + 1) == std::string::npos &&
        remainder.find_first_of(" \t\n\r\f\v", 0) == std::string::npos) {
      return buildRemote("github.com", {remainder.substr(0, slash), remainder.substr(slash + 1)},
                         std::nullopt, std::nullopt);
    }
  }

  if (cleaned.find("://") == std::string::npos) {
    // scp-like remote: [user@]host:path
    const size_t colon = cleaned.find(':');
    if (colon != std::string::npos && colon > 0) {
      const std::string prefix = cleaned.substr(0, colon);
      const std::string at = prefix.rfind('@') != std::string::npos
                                 ? prefix.substr(0, prefix.rfind('@'))
                                 : std::string();
      (void)at;
      const std::string hostCandidate = prefix.rfind('@') != std::string::npos
                                            ? prefix.substr(prefix.rfind('@') + 1)
                                            : prefix;
      const bool spaceOrSlash = std::any_of(prefix.begin(), prefix.end(), [](char c) {
        return c == '/' || isAsciiSpace(c);
      });
      if (!hostCandidate.empty() && !spaceOrSlash) {
        return buildRemote(hostCandidate, parts(cleaned.substr(colon + 1)), cleaned, std::nullopt);
      }
    }

    const std::vector<std::string> direct = parts(cleaned);
    if (direct.size() >= 2 && hostLike(direct[0])) {
      std::vector<std::string> segments(direct.begin() + 1, direct.end());
      return buildRemote(direct[0], std::move(segments), std::nullopt, std::nullopt);
    }
    if (direct.size() == 2) {
      return buildRemote("github.com", direct, std::nullopt, std::nullopt);
    }
  }

  const std::optional<Url> url = parseUrl(cleaned);
  if (!url) return std::nullopt;
  if (url->protocol == "file:") return buildFile(cleaned, url->pathname);
  const std::vector<std::string> segments = parts(url->pathname);
  const std::string repositoryPath = [&segments]() {
    std::string out;
    for (const std::string &segment : segments) {
      if (!out.empty()) out.push_back('/');
      out += segment;
    }
    return out;
  }();
  const std::optional<std::string> remote =
      url->host == "github.com" ? std::optional<std::string>(githubRemote(repositoryPath))
                                : std::optional<std::string>(cleaned);
  return buildRemote(url->host, segments, remote, url->protocol);
}

Reference parseRemote(const std::string &input) {
  const std::optional<Reference> reference = parse(input);
  if (!reference) {
    throw InvalidReferenceError(
        input, "Repository must be a git URL, host/path reference, or GitHub owner/repo shorthand");
  }
  if (!isRemote(*reference)) {
    throw UnsupportedLocalRepositoryError(input, "Local file repositories are not supported");
  }
  return *reference;
}

void validateBranch(const std::string &branch) {
  bool valid = !branch.empty() && branch.front() != '-' && branch.find("..") == std::string::npos;
  for (char c : branch) {
    const bool allowed = std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '/' || c == '_' ||
                         c == '.' || c == '-';
    if (!allowed) {
      valid = false;
      break;
    }
  }
  if (!valid) {
    throw InvalidBranchError(
        branch,
        "Branch must contain only alphanumeric characters, /, _, ., and -, and cannot start with - or "
        "contain ..");
  }
}

bool isFile(const Reference &reference) { return reference.protocol == "file:"; }
bool isRemote(const Reference &reference) { return !isFile(reference); }

std::string cachePath(const std::string &root, const Reference &reference,
                      const std::optional<std::string> &branch) {
  std::filesystem::path path(root);
  for (const std::string &part : split(reference.host, ':')) path /= part;
  for (const std::string &segment : reference.segments) path /= segment;
  std::string out = path.string();
  if (branch) out += "@" + encodeURIComponent(*branch);
  return out;
}

std::string cacheIdentity(const Reference &reference) {
  return reference.host + "/" + reference.path;
}

bool same(const Reference &left, const Reference &right) {
  return cacheIdentity(left) == cacheIdentity(right);
}

}  // namespace lazycode::util::repository
