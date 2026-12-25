#include "schema/location_service_map.hpp"

#include <cstdint>
#include <string>
#include <string_view>

#include "schema/builtins_instructions.hpp"

namespace lazycode::schema::location_service_map {
namespace {

constexpr char kDot = '.';
constexpr char kSlash = '/';
constexpr char kBackslash = '\\';
constexpr char kColon = ':';

bool isSeparator(char value, bool windows) {
  return value == kSlash || (windows && value == kBackslash);
}

bool isLetter(char value) {
  const unsigned char code = static_cast<unsigned char>(value);
  return (code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z');
}

// Node's path.normalizeString: collapses separators, `.` and `..` segments.
std::string normalizeString(std::string_view path, bool allowAboveRoot, char separator, bool windows) {
  std::string res;
  std::size_t lastSegmentLength = 0;
  std::int64_t lastSlash = -1;
  int dots = 0;
  char code = 0;
  for (std::size_t index = 0; index <= path.size(); ++index) {
    if (index < path.size()) {
      code = path[index];
    } else if (isSeparator(code, windows)) {
      break;
    } else {
      code = kSlash;
    }
    if (isSeparator(code, windows)) {
      const auto at = static_cast<std::int64_t>(index);
      if (lastSlash == at - 1 || dots == 1) {
        // A repeated separator or "." segment: skip it.
      } else if (dots == 2) {
        const bool endsWithDotSegment =
            res.size() < 2 || lastSegmentLength != 2 || res[res.size() - 1] != kDot || res[res.size() - 2] != kDot;
        if (endsWithDotSegment) {
          if (res.size() > 2) {
            const std::size_t slash = res.rfind(separator);
            if (slash == std::string::npos) {
              res.clear();
              lastSegmentLength = 0;
            } else {
              res.resize(slash);
              const std::size_t previous = res.rfind(separator);
              lastSegmentLength = previous == std::string::npos ? res.size() : res.size() - 1 - previous;
            }
            lastSlash = at;
            dots = 0;
            continue;
          } else if (!res.empty()) {
            res.clear();
            lastSegmentLength = 0;
            lastSlash = at;
            dots = 0;
            continue;
          }
        }
        if (allowAboveRoot) {
          if (!res.empty()) {
            res += separator;
            res += "..";
          } else {
            res += "..";
          }
          lastSegmentLength = 2;
        }
      } else {
        if (!res.empty()) res += separator;
        const std::size_t start = lastSlash < 0 ? 0 : static_cast<std::size_t>(lastSlash + 1);
        res.append(path.substr(start, index - start));
        lastSegmentLength = lastSlash < 0 ? index : index - static_cast<std::size_t>(lastSlash) - 1;
      }
      lastSlash = at;
      dots = 0;
    } else if (code == kDot && dots != -1) {
      ++dots;
    } else {
      dots = -1;
    }
  }
  return res;
}

// Mirrors Node's path.posix.normalize, including trailing-separator handling.
std::string normalizePosix(std::string_view input) {
  if (input.empty()) return ".";
  const bool absolute = input.front() == kSlash;
  const bool trailingSeparator = input.back() == kSlash;
  std::string path = normalizeString(input, !absolute, kSlash, false);
  if (path.empty()) {
    if (absolute) return "/";
    return trailingSeparator ? "./" : ".";
  }
  if (trailingSeparator) path += kSlash;
  if (absolute) {
    path.insert(path.begin(), kSlash);
  }
  return path;
}

// Mirrors Node's path.win32.normalize (including UNC and device-root rules).
std::string normalizeWin32(const std::string &path) {
  const std::size_t len = path.size();
  if (len == 0) return ".";
  std::size_t rootEnd = 0;
  std::string device;
  bool hasDevice = false;
  bool absolute = false;
  const char code = path[0];
  if (len == 1) return isSeparator(code, true) ? "\\" : path;
  if (isSeparator(code, true)) {
    absolute = true;
    if (isSeparator(path[1], true)) {
      std::size_t index = 2;
      std::size_t last = index;
      while (index < len && !isSeparator(path[index], true)) ++index;
      if (index < len && index != last) {
        const std::string firstPart = path.substr(last, index - last);
        last = index;
        while (index < len && isSeparator(path[index], true)) ++index;
        if (index < len && index != last) {
          last = index;
          while (index < len && !isSeparator(path[index], true)) ++index;
          if (index == len) {
            // A UNC root with nothing left to process keeps its trailing slash.
            return "\\\\" + firstPart + "\\" + path.substr(last) + "\\";
          }
          if (index != last) {
            device = "\\\\" + firstPart + "\\" + path.substr(last, index - last);
            hasDevice = true;
            rootEnd = index;
          }
        }
      }
    } else {
      rootEnd = 1;
    }
  } else if (isLetter(code) && path[1] == kColon) {
    device = path.substr(0, 2);
    hasDevice = true;
    rootEnd = 2;
    if (len > 2 && isSeparator(path[2], true)) {
      absolute = true;
      rootEnd = 3;
    }
  }

  std::string tail =
      rootEnd < len ? normalizeString(std::string_view(path).substr(rootEnd), !absolute, '\\', true) : std::string();
  if (tail.empty() && !absolute) tail = ".";
  if (!tail.empty() && isSeparator(path[len - 1], true)) tail += kBackslash;
  if (!absolute && !hasDevice && path.find(kColon) != std::string::npos) {
    // Node's CVE-2024-36139 guard: keep a relative normalized tail from
    // becoming an absolute Windows path.
    if (tail.size() >= 2 && isLetter(tail[0]) && tail[1] == kColon) {
      return ".\\" + tail;
    }
    std::size_t colon = path.find(kColon);
    while (colon != std::string::npos) {
      if (colon == len - 1 || isSeparator(path[colon + 1], true)) {
        return ".\\" + tail;
      }
      colon = path.find(kColon, colon + 1);
    }
  }
  if (!hasDevice) return absolute ? "\\" + tail : tail;
  return absolute ? device + "\\" + tail : device + tail;
}

// Length of `path.win32.parse(normalized).root`, as used by canonical().
std::size_t win32RootLength(const std::string &path) {
  const std::size_t len = path.size();
  if (len == 0) return 0;
  const char code = path[0];
  if (len == 1) return isSeparator(code, true) ? 1 : 0;
  std::size_t rootEnd = 0;
  if (isSeparator(code, true)) {
    rootEnd = 1;
    if (isSeparator(path[1], true)) {
      std::size_t index = 2;
      std::size_t last = index;
      while (index < len && !isSeparator(path[index], true)) ++index;
      if (index < len && index != last) {
        last = index;
        while (index < len && isSeparator(path[index], true)) ++index;
        if (index < len && index != last) {
          last = index;
          while (index < len && !isSeparator(path[index], true)) ++index;
          if (index == len) {
            rootEnd = index;
          } else if (index != last) {
            rootEnd = index + 1;
          }
        }
      }
    }
  } else if (isLetter(code) && path[1] == kColon) {
    if (len <= 2) return len;
    rootEnd = 2;
    if (isSeparator(path[2], true)) {
      if (len == 3) return 3;
      rootEnd = 3;
    }
  }
  return rootEnd;
}

}  // namespace

location::Ref canonical(const location::Ref &ref, bool win32Host) {
  // Workspace refs can hold remote POSIX paths even on a Windows host.
  const bool windows = win32Host && !ref.directory.starts_with("/");
  const std::string normalized = windows ? normalizeWin32(ref.directory) : normalizePosix(ref.directory);
  const char separator = windows ? kBackslash : kSlash;
  const std::size_t rootLength = windows ? win32RootLength(normalized) : (normalized.starts_with("/") ? 1 : 0);
  const bool trailing = !normalized.empty() && normalized.back() == separator && normalized.size() > rootLength;
  return location::Ref{
      trailing ? normalized.substr(0, normalized.size() - 1) : normalized,
      ref.workspaceID,
  };
}

location::Ref canonical(const location::Ref &ref) {
  return canonical(ref, builtins_instructions::platformName() == "win32");
}

}  // namespace lazycode::schema::location_service_map
