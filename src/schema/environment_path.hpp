#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"
#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::schema::environment_path {

struct Parsed {
  std::string environment;
  // The rest as written, `/...`, `~...`, or a drive or backslash path.
  std::string path;

  bool operator==(const Parsed &) const = default;
};

// No paired machine has this name; re-exported as `Machines.NotFound`.
struct NotFound {
  static constexpr std::string_view type = "Machines.NotFound";

  std::string machine;

  std::string message() const;

  bool operator==(const NotFound &) const = default;
};

struct NotAbsolute {
  static constexpr std::string_view type = "Machine.NotAbsolute";

  std::string machine;
  // The machine runs Windows, where an absolute path starts at a drive.
  std::optional<bool> windows;

  std::string message() const;

  bool operator==(const NotAbsolute &) const = default;
};

struct WindowsShareNotAllowed {
  static constexpr std::string_view type = "Machine.WindowsShareNotAllowed";

  std::string machine;
  std::string text;

  std::string message() const;

  bool operator==(const WindowsShareNotAllowed &) const = default;
};

using Error = std::variant<NotFound, NotAbsolute, WindowsShareNotAllowed>;

// Splits `local:/a`, `gpu:/work/a`, `gpu:~/a`, `win:C:\a`, or `wrk_...:/workspace`
// into an environment and the rest. A bare Windows drive (`C:\a`) or any URL
// (`skill://`, `https://`) is not an environment path.
std::optional<Parsed> parse(std::string_view text, std::optional<bool> hostWindows = std::nullopt);

// Reads text someone typed: an environment path, or nothing when it is a plain
// path in the current environment. Non-rooted `name:relative` text is refused
// for reserved environment prefixes (`local:`, `wrk_...:`) and known paired
// machines, and invalid/uppercase machine-like rooted prefixes are refused so
// typos never silently resolve locally under cwd.
Result<std::optional<Parsed>, Error> typed(std::string_view text,
                                           const std::function<bool(const std::string &)> &has,
                                           std::optional<bool> hostWindows = std::nullopt);

// An environment path's text: what `parse` reads back.
std::string format(std::string_view environment, std::string_view path);

// Formats an addressable path or permission resource in `environment`.
std::string resource(std::string_view environment, std::string_view value,
                     const util::media::PathFlavor &rules);

// Whether `written` requests home expansion under `rules` (`~`, `~/...`, and
// `~\...` on Windows).
bool isHomePath(std::string_view written, const util::media::PathFlavor &rules);

struct ResolvePrefixedInput {
  std::string machine;
  std::string written;
  util::media::PathFlavor rules{false};
  // Raw typed text used when rejecting Windows network shares or device paths.
  std::optional<std::string> text;
  // Resolves the target environment's home directory when `written` starts
  // with `~` or `~/` (or `~\` on Windows).
  std::function<std::optional<std::string>()> home;
  // Base directory for resolving relative paths when requireAbsolute is false.
  std::optional<std::string> origin;
  bool requireAbsolute = true;
  bool rejectWindowsShare = false;
};

// Expands a leading `~` (when supported by `rules` and `home`), validates
// Windows drive-root / absoluteness rules, optionally refuses Windows UNC
// shares and device paths, and returns the resolved or normalized target path.
Result<std::string, Error> resolvePrefixed(const ResolvePrefixedInput &input);

// A local path's text, kept from reading as an environment path via a leading `./`.
std::string local(std::string_view path, bool reservedOnly = false);

}  // namespace lazycode::schema::environment_path

namespace lazycode::schema {

template <>
struct Codec<environment_path::NotFound> {
  static environment_path::NotFound decode(const Json &value);
  static Json encode(const environment_path::NotFound &value);
};

template <>
struct Codec<environment_path::NotAbsolute> {
  static environment_path::NotAbsolute decode(const Json &value);
  static Json encode(const environment_path::NotAbsolute &value);
};

template <>
struct Codec<environment_path::WindowsShareNotAllowed> {
  static environment_path::WindowsShareNotAllowed decode(const Json &value);
  static Json encode(const environment_path::WindowsShareNotAllowed &value);
};

}  // namespace lazycode::schema
