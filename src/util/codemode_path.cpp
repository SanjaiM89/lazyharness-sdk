#include "util/codemode_path.hpp"

#include <utility>

namespace lazycode::util::codemode_path {

Result<WorkingDirectory, MissingLocation> workingContext(
    const std::optional<WorkingDirectory> &cwd,
    const std::optional<LocationWorkingDirectory> &location, media::PathFlavor hostRules) {
  if (cwd) return Result<WorkingDirectory, MissingLocation>::ok(*cwd);
  if (location) {
    return Result<WorkingDirectory, MissingLocation>::ok(WorkingDirectory{
        .absolute = location->directory,
        .rules = location->environmentRules.value_or(hostRules),
    });
  }
  return Result<WorkingDirectory, MissingLocation>::err(MissingLocation{});
}

Flavor flavor(FlavorKind kind, const WorkingDirectory &hostContext) {
  switch (kind) {
    case FlavorKind::host:
      return Flavor{.rules = hostContext.rules, .directory = hostContext.absolute};
    case FlavorKind::posix:
      return Flavor{.rules = media::PathFlavor(false), .directory = "/"};
    case FlavorKind::win32:
      return Flavor{.rules = media::PathFlavor(true), .directory = "\\"};
  }
  return Flavor{.rules = hostContext.rules, .directory = hostContext.absolute};
}

std::string resolve(const Flavor &context, const std::vector<std::string> &parts) {
  std::string current = context.directory;
  for (const auto &part : parts) {
    if (context.rules.isAbsolute(part)) {
      current = part;
    } else {
      current = context.rules.resolve(current, part);
    }
  }
  return context.rules.normalize(current);
}

std::string relative(const Flavor &context, std::string_view from, std::string_view to) {
  return context.rules.relative(resolve(context, {std::string(from)}), resolve(context, {std::string(to)}));
}

}  // namespace lazycode::util::codemode_path
