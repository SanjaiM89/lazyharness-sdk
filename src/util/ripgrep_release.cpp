#include "util/ripgrep_release.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>

namespace lazycode::util::ripgrep_release {

namespace {

struct WinParts {
  std::string drive;  // empty for relative/rooted paths; "C:" for drive paths
  bool unc = false;
  bool rooted = false;
  std::vector<std::string> segments;
};

std::string lowerAscii(std::string_view value) {
  std::string out(value);
  for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool isWindowsSeparator(char c) { return c == '\\' || c == '/'; }

std::vector<std::string> collapseSegments(std::string_view rest, bool absolute) {
  std::vector<std::string> segments;
  std::size_t start = 0;
  while (start <= rest.size()) {
    std::size_t end = start;
    while (end < rest.size() && !isWindowsSeparator(rest[end])) ++end;
    const std::string_view part = rest.substr(start, end - start);
    if (part.empty() || part == ".") {
      // skip
    } else if (part == "..") {
      if (!segments.empty() && segments.back() != "..") {
        segments.pop_back();
      } else if (!absolute) {
        segments.emplace_back("..");
      }
    } else {
      segments.emplace_back(part);
    }
    if (end == rest.size()) break;
    start = end + 1;
  }
  return segments;
}

WinParts parseWindows(std::string_view input) {
  WinParts out;
  if (input.size() >= 2 && isWindowsSeparator(input[1]) && isWindowsSeparator(input[0])) {
    out.unc = true;
    out.rooted = true;
    // Keep the server and share as leading segments.
    std::size_t start = 2;
    for (int index = 0; index < 2 && start <= input.size(); ++index) {
      std::size_t end = start;
      while (end < input.size() && !isWindowsSeparator(input[end])) ++end;
      if (end > start) out.segments.emplace_back(input.substr(start, end - start));
      if (end == input.size()) return out;
      start = end + 1;
    }
    auto rest = collapseSegments(input.substr(start), true);
    out.segments.insert(out.segments.end(), rest.begin(), rest.end());
    return out;
  }
  if (input.size() >= 2 && input[1] == ':' &&
      ((input[0] >= 'A' && input[0] <= 'Z') || (input[0] >= 'a' && input[0] <= 'z'))) {
    out.drive = std::string(input.substr(0, 2));
    std::size_t restStart = 2;
    if (restStart < input.size() && isWindowsSeparator(input[restStart])) {
      out.rooted = true;
      ++restStart;
    }
    out.segments = collapseSegments(input.substr(restStart), out.rooted);
    return out;
  }
  if (!input.empty() && isWindowsSeparator(input[0])) {
    out.rooted = true;
    out.segments = collapseSegments(input.substr(1), true);
    return out;
  }
  out.segments = collapseSegments(input, false);
  return out;
}

std::string formatWindows(const WinParts &parts) {
  std::string out;
  if (parts.unc) {
    out = "\\\\";
    for (std::size_t i = 0; i < parts.segments.size(); ++i) {
      if (i > 0) out += "\\";
      out += parts.segments[i];
    }
    return out;
  }
  if (!parts.drive.empty()) out += parts.drive;
  if (parts.rooted) out += "\\";
  for (std::size_t i = 0; i < parts.segments.size(); ++i) {
    if (i > 0 || (!out.empty() && out.back() != '\\')) out += "\\";
    out += parts.segments[i];
  }
  return out;
}

WinParts resolveWindows(std::string_view input) {
  WinParts parts = parseWindows(input);
  if (parts.unc) return parts;
  if (parts.drive.empty() && (parts.rooted || !parts.segments.empty())) {
    // Relative and root-relative paths resolve on a synthetic current drive;
    // only relative coordinates between two paths matter here.
    parts.drive = "C:";
    parts.rooted = true;
  }
  if (!parts.drive.empty() && !parts.rooted && !parts.segments.empty()) {
    // Drive-relative path (e.g. C:foo) is rooted on that drive for our use.
    parts.rooted = true;
  }
  if (!parts.drive.empty() && !parts.rooted) {
    parts.rooted = true;
  }
  return parts;
}

std::string joinWindows(const std::vector<std::string> &parts) {
  std::string joined;
  for (const auto &part : parts) {
    if (part.empty()) continue;
    if (!joined.empty() && !isWindowsSeparator(joined.back())) joined += "\\";
    joined += part;
  }
  return formatWindows(parseWindows(joined));
}

std::string relativeWindows(const std::string &from, const std::string &to) {
  WinParts a = resolveWindows(from);
  WinParts b = resolveWindows(to);
  const std::string driveA = lowerAscii(a.drive);
  const std::string driveB = lowerAscii(b.drive);
  if (a.unc != b.unc || driveA != driveB) return formatWindows(b);

  std::vector<std::string> aSeg = a.segments;
  std::vector<std::string> bSeg = b.segments;
  if (a.unc) {
    // Server/share differences cannot be expressed with `..`.
    if (aSeg.size() < 2 || bSeg.size() < 2 || lowerAscii(aSeg[0]) != lowerAscii(bSeg[0]) ||
        lowerAscii(aSeg[1]) != lowerAscii(bSeg[1])) {
      return formatWindows(b);
    }
  }
  std::size_t common = 0;
  const std::size_t limit = std::min(aSeg.size(), bSeg.size());
  while (common < limit && lowerAscii(aSeg[common]) == lowerAscii(bSeg[common])) ++common;

  std::vector<std::string> out;
  for (std::size_t i = common; i < aSeg.size(); ++i) out.emplace_back("..");
  for (std::size_t i = common; i < bSeg.size(); ++i) out.emplace_back(bSeg[i]);
  std::string result;
  for (std::size_t i = 0; i < out.size(); ++i) {
    if (i > 0) result += "\\";
    result += out[i];
  }
  return result;
}

std::string windowsSystemRoot(const std::optional<std::string> &systemRoot) {
  if (systemRoot) return *systemRoot;
  const char *env = std::getenv("SystemRoot");
  if (env != nullptr) return std::string(env);
  return "C:\\Windows";
}

}  // namespace

const std::map<std::string, PlatformConfig> &platforms() {
  static const std::map<std::string, PlatformConfig> values = {
      {"arm64-darwin",
       {"aarch64-apple-darwin", "tar.gz", "5a145656d5067144001bfce6648767fd3254599aa736f1ffdb7fb907760b8ca1"}},
      {"arm64-linux",
       {"aarch64-unknown-linux-gnu", "tar.gz", "0b0bddcfaf42be1f3c56bf929d70defd1a2d96f2577aecbd7029a3734ddb4740"}},
      {"arm64-linux-musl",
       {"aarch64-unknown-linux-musl", "tar.gz", "374f1886be881e8e8683d7107278f7af1b6017fda75eb97de71f5783f42b0110"}},
      {"x64-darwin",
       {"x86_64-apple-darwin", "tar.gz", "aa9183b0e0bfac03c5818895ad18b75001c402d230063898abfe5a58cd413caa"}},
      {"x64-linux",
       {"x86_64-unknown-linux-musl", "tar.gz", "54268ab4643c00a290a29b0086066d64b3f56236dd805ec64629a86f9bd29fd0"}},
      {"arm64-win32",
       {"aarch64-pc-windows-msvc", "zip", "3302ede09745d33ca2b287bf3c6434c54cb35c3b408a7d3a265939961add5a1a"}},
      {"ia32-win32",
       {"i686-pc-windows-msvc", "zip", "13516d80b8851949e5929b27accfa07b5df2228791f93f8422a6c7a25b7b2980"}},
      {"x64-win32",
       {"x86_64-pc-windows-msvc", "zip", "f418ae83e63046a94a7b5f3a44bf3a169f66e689164856ecee02547131c73931"}},
  };
  return values;
}

const PlatformConfig *platform(std::string_view key) {
  const auto &all = platforms();
  const auto found = all.find(std::string(key));
  return found == all.end() ? nullptr : &found->second;
}

Extraction extraction(const std::string &archive, const std::string &dir, std::string_view extension, bool windows,
                      std::optional<std::string> systemRoot) {
  if (windows) {
    const std::string root = windowsSystemRoot(systemRoot);
    return Extraction{joinWindows({root, "System32", "tar.exe"}), {"-xf", relativeWindows(dir, archive)}};
  }
  if (extension == "zip") return Extraction{"unzip", {"-oq", archive, "-d", dir}};
  return Extraction{"tar", {"-xzf", archive, "-C", dir}};
}

}  // namespace lazycode::util::ripgrep_release
