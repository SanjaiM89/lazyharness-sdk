#include "schema/environment_path.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "schema/builtins_instructions.hpp"
#include "schema/machine.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::environment_path {
namespace {

using util::media::PathFlavor;

bool isLetter(char value) { return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z'); }

bool isSeparator(char value) { return value == '/' || value == '\\'; }

char separatorFor(const PathFlavor &rules) { return rules.isWindows() ? '\\' : '/'; }

bool hostIsWindows() { return builtins_instructions::platformName() == "win32"; }

// ^[A-Za-z][A-Za-z0-9._-]{1,62}$
bool machineLikePrefix(std::string_view value) {
  if (value.size() < 2 || value.size() > 63) return false;
  if (!isLetter(value[0])) return false;
  for (size_t index = 1; index < value.size(); index++) {
    const char c = value[index];
    if (!(isLetter(c) || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return false;
  }
  return true;
}

// ^(?:\/(?!\/)|~|[A-Za-z]:[\\/]|\\)$
bool rootedRest(std::string_view path) {
  if (!path.empty() && path[0] == '/') return path.size() == 1 || path[1] != '/';
  if (!path.empty() && path[0] == '~') return true;
  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':' && isSeparator(path[2])) return true;
  if (!path.empty() && path[0] == '\\') return true;
  return false;
}

bool isDriveRooted(std::string_view path) {
  return path.size() >= 3 && isLetter(path[0]) && path[1] == ':' && isSeparator(path[2]);
}

bool isReservedPrefix(std::string_view name) {
  return name == "local" || workspace_id::isValid(name);
}

bool isEnvironmentPrefix(std::string_view name) {
  return isReservedPrefix(name) || machine::isValidName(name);
}

// Keeps source order for the first colon with at least two characters before it.
std::optional<Parsed> splitColon(std::string_view text) {
  const size_t colon = text.find(':');
  if (colon == std::string_view::npos || colon <= 1) return std::nullopt;
  return Parsed{std::string(text.substr(0, colon)), std::string(text.substr(colon + 1))};
}

bool rooted(const Parsed &named, bool windowsHost) {
  const std::string_view path = named.path;
  if (!path.empty() && (path[0] == '/' || path[0] == '~')) return true;
  if (machine::isValidName(named.environment) && (isDriveRooted(path) || (!path.empty() && path[0] == '\\'))) {
    return true;
  }
  if (named.environment == "local" && windowsHost) {
    if (isDriveRooted(path)) return true;
    if (path.size() >= 2 && path[0] == '\\' && path[1] == '\\') return true;
  }
  return false;
}

// Node path.win32.parse(path).root.length, categorised only where it matters:
// drive roots (>2), drive-relative paths (2), root-relative/UNC-without-share (1),
// and relative paths (0).
size_t winRootLength(std::string_view path) {
  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':' && isSeparator(path[2])) return 3;
  if (path.size() >= 2 && isLetter(path[0]) && path[1] == ':') return 2;
  if (path.size() >= 2 && isSeparator(path[0]) && isSeparator(path[1])) {
    size_t index = 2;
    const size_t serverStart = index;
    while (index < path.size() && !isSeparator(path[index])) index++;
    const std::string_view server = path.substr(serverStart, index - serverStart);
    if (server.empty() || index >= path.size()) return 1;
    index++;
    const size_t shareStart = index;
    while (index < path.size() && !isSeparator(path[index])) index++;
    const std::string_view share = path.substr(shareStart, index - shareStart);
    if (share.empty()) return 1;
    return std::max<size_t>(index, 3);
  }
  if (!path.empty() && isSeparator(path[0])) return 1;
  return 0;
}

std::string normalizePath(const PathFlavor &rules, std::string_view path) {
  std::string result = rules.normalize(path);
  if (path.empty() || !isSeparator(path.back())) return result;
  if (result.empty()) return std::string(1, separatorFor(rules));
  if (!isSeparator(result.back())) result.push_back(separatorFor(rules));
  return result;
}

std::string joinPaths(const PathFlavor &rules, std::string_view left, std::string_view right) {
  if (right.empty()) return normalizePath(rules, left);
  std::string combined;
  if (!left.empty()) combined.assign(left);
  if (!left.empty() && !isSeparator(combined.back())) combined.push_back(separatorFor(rules));
  combined.append(right);
  return normalizePath(rules, combined);
}

// The root of an absolute Windows origin path, used to resolve a root-relative
// path such as `\x` against the origin's drive or UNC share.
std::string windowsOriginRoot(std::string_view origin) {
  if (origin.size() >= 3 && isLetter(origin[0]) && origin[1] == ':' && isSeparator(origin[2])) {
    return std::string(origin.substr(0, 1)) + ":\\";
  }
  if (origin.size() >= 2 && isSeparator(origin[0]) && isSeparator(origin[1])) {
    size_t index = 2;
    const size_t serverStart = index;
    while (index < origin.size() && !isSeparator(origin[index])) index++;
    const std::string_view server = origin.substr(serverStart, index - serverStart);
    if (!server.empty() && index < origin.size()) {
      index++;
      const size_t shareStart = index;
      while (index < origin.size() && !isSeparator(origin[index])) index++;
      const std::string_view share = origin.substr(shareStart, index - shareStart);
      if (!share.empty()) {
        return "\\\\" + std::string(server) + "\\" + std::string(share) + "\\";
      }
    }
  }
  return "\\";
}

std::string resolveWindows(const PathFlavor &rules, std::string_view origin, std::string_view path) {
  const size_t root = winRootLength(path);
  if (root > 2) return normalizePath(rules, path);
  if (root == 1) return normalizePath(rules, windowsOriginRoot(origin) + std::string(path.substr(1)));
  if (root == 2) return normalizePath(rules, path);
  return joinPaths(rules, origin, path);
}

std::string resolvePosix(const PathFlavor &rules, std::string_view origin, std::string_view path) {
  if (!path.empty() && path[0] == '/') return normalizePath(rules, path);
  if (!origin.empty() && origin[0] == '/') return joinPaths(rules, origin, path);
  return normalizePath(rules, path);
}

bool isDrivePath(std::string_view value) {
  return value.size() >= 3 && isLetter(value[0]) && value[1] == ':' && isSeparator(value[2]);
}

std::string jsonString(std::string_view value) { return Json(std::string(value)).dump(); }

}  // namespace

std::string NotFound::message() const { return "No machine named " + jsonString(machine) + "."; }

std::string NotAbsolute::message() const {
  const std::string absolute = windows.value_or(false) ? machine + ":C:\\…" : machine + ":/…";
  return "Machine paths are absolute or start with ~/: write " + absolute + " or " + machine +
         ":~/… (for a local folder with that name, start with ./)";
}

std::string WindowsShareNotAllowed::message() const {
  return "Windows network shares and device paths are not read on machines: " + jsonString(text) + ". Write " +
         machine + ":C:\\… or " + machine + ":~/…";
}

std::optional<Parsed> parse(std::string_view text, std::optional<bool> hostWindows) {
  const auto parts = splitColon(text);
  if (!parts || parts->path.starts_with("//") || !isEnvironmentPrefix(parts->environment)) return std::nullopt;
  if (!rooted(*parts, hostWindows.value_or(hostIsWindows()))) return std::nullopt;
  return parts;
}

Result<std::optional<Parsed>, Error> typed(std::string_view text,
                                           const std::function<bool(const std::string &)> &has,
                                           std::optional<bool> hostWindows) {
  const auto parts = splitColon(text);
  if (!parts || parts->path.starts_with("//")) return Result<std::optional<Parsed>, Error>::ok(std::nullopt);
  const bool windowsHost = hostWindows.value_or(hostIsWindows());
  if (isEnvironmentPrefix(parts->environment)) {
    if (rooted(*parts, windowsHost)) return Result<std::optional<Parsed>, Error>::ok(*parts);
    if (has && has(parts->environment)) {
      return Result<std::optional<Parsed>, Error>::err(
          NotAbsolute{.machine = parts->environment, .windows = std::nullopt});
    }
    return Result<std::optional<Parsed>, Error>::ok(std::nullopt);
  }
  if (machineLikePrefix(parts->environment) && rootedRest(parts->path)) {
    return Result<std::optional<Parsed>, Error>::err(NotFound{.machine = parts->environment});
  }
  return Result<std::optional<Parsed>, Error>::ok(std::nullopt);
}

std::string format(std::string_view environment, std::string_view path) {
  return std::string(environment) + ":" + std::string(path);
}

std::string resource(std::string_view environment, std::string_view value, const PathFlavor &rules) {
  if (!rules.isWindows()) return format(environment, value);
  std::string native = normalizePath(rules, value);
  if (isDrivePath(native)) {
    std::replace(native.begin(), native.end(), '\\', '/');
  }
  return format(environment, native);
}

bool isHomePath(std::string_view written, const PathFlavor &rules) {
  return written == "~" || written.starts_with("~/") || (rules.isWindows() && written.starts_with("~\\"));
}

Result<std::string, Error> resolvePrefixed(const ResolvePrefixedInput &input) {
  const bool windows = input.rules.isWindows();
  std::optional<std::string> home;
  if (isHomePath(input.written, input.rules) && input.home) home = input.home();
  const std::string rootedPath =
      home ? joinPaths(input.rules, *home, std::string_view(input.written).substr(1)) : input.written;
  // A UNC share (`\\server\share`, `\\?\UNC\…`) or a device path (`\\.\…`, `\\?\…`)
  // is refused when requested: reaching for a share signs the machine in to
  // that server, which a path in a markdown image could name.
  if (input.rejectWindowsShare && windows && rootedPath.size() >= 2 && isSeparator(rootedPath[0]) &&
      isSeparator(rootedPath[1])) {
    return Result<std::string, Error>::err(WindowsShareNotAllowed{
        .machine = input.machine,
        .text = input.text.value_or(format(input.machine, input.written)),
    });
  }
  const size_t winRoot = windows ? winRootLength(rootedPath) : 0;
  const bool absolute = windows ? winRoot > 2 : input.rules.isAbsolute(rootedPath);
  if (rootedPath.starts_with("~") || (input.requireAbsolute && !absolute) || winRoot == 2) {
    return Result<std::string, Error>::err(NotAbsolute{
        .machine = input.machine,
        .windows = windows ? std::optional<bool>(true) : std::nullopt,
    });
  }
  std::string resolved;
  if (input.origin) {
    resolved = windows ? resolveWindows(input.rules, *input.origin, rootedPath)
                       : resolvePosix(input.rules, *input.origin, rootedPath);
  } else {
    resolved = normalizePath(input.rules, rootedPath);
  }
  return Result<std::string, Error>::ok(std::move(resolved));
}

std::string local(std::string_view path, bool reservedOnly) {
  const auto parsed = parse(path);
  if (!parsed) return std::string(path);
  if (reservedOnly && !isReservedPrefix(parsed->environment)) return std::string(path);
  return "./" + std::string(path);
}

}  // namespace lazycode::schema::environment_path

namespace lazycode::schema {
namespace ep = environment_path;

ep::NotFound Codec<ep::NotFound>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");
  if (tag != "Machines.NotFound") fields.fail("_tag", "expected Machines.NotFound");
  return ep::NotFound{.machine = fields.required<std::string>("machine")};
}

Json Codec<ep::NotFound>::encode(const ep::NotFound &value) {
  return Json{{"_tag", "Machines.NotFound"}, {"machine", value.machine}};
}

ep::NotAbsolute Codec<ep::NotAbsolute>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");
  if (tag != "Machine.NotAbsolute") fields.fail("_tag", "expected Machine.NotAbsolute");
  ep::NotAbsolute out;
  out.machine = fields.required<std::string>("machine");
  out.windows = fields.optional<bool>("windows");
  return out;
}

Json Codec<ep::NotAbsolute>::encode(const ep::NotAbsolute &value) {
  Json out = Json::object();
  out["_tag"] = "Machine.NotAbsolute";
  out["machine"] = value.machine;
  put(out, "windows", value.windows);
  return out;
}

ep::WindowsShareNotAllowed Codec<ep::WindowsShareNotAllowed>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");
  if (tag != "Machine.WindowsShareNotAllowed") fields.fail("_tag", "expected Machine.WindowsShareNotAllowed");
  ep::WindowsShareNotAllowed out;
  out.machine = fields.required<std::string>("machine");
  out.text = fields.required<std::string>("text");
  return out;
}

Json Codec<ep::WindowsShareNotAllowed>::encode(const ep::WindowsShareNotAllowed &value) {
  return Json{{"_tag", "Machine.WindowsShareNotAllowed"}, {"machine", value.machine}, {"text", value.text}};
}

}  // namespace lazycode::schema
