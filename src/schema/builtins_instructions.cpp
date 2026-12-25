#include "schema/builtins_instructions.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <utility>
#include <vector>

namespace lazycode::schema::builtins_instructions {

namespace inst = ::lazycode::util::instructions;

namespace {

std::string joinLines(const std::vector<std::string> &lines) {
  std::string out;
  for (size_t index = 0; index < lines.size(); ++index) {
    if (index != 0) out.push_back('\n');
    out += lines[index];
  }
  return out;
}

std::string box(const std::vector<std::string> &lines) {
  std::vector<std::string> framed;
  framed.reserve(lines.size() + 2);
  framed.push_back("<env>");
  framed.insert(framed.end(), lines.begin(), lines.end());
  framed.push_back("</env>");
  return joinLines(framed);
}

bool hasTruthyMachine(const std::optional<Cwd> &cwd) {
  return cwd && cwd->machine && !cwd->machine->empty();
}

}  // namespace

std::string platformName() {
#if defined(_WIN32)
  return "win32";
#elif defined(__APPLE__)
  return "darwin";
#elif defined(__linux__)
  return "linux";
#elif defined(__FreeBSD__)
  return "freebsd";
#elif defined(__OpenBSD__)
  return "openbsd";
#elif defined(__sun)
  return "sunos";
#else
  return "unknown";
#endif
}

int64_t nowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string dateString(int64_t epochMillis) {
  const auto seconds =
      std::chrono::floor<std::chrono::seconds>(std::chrono::milliseconds(epochMillis)).count();
  const std::time_t time = static_cast<std::time_t>(seconds);
  std::tm broken{};
  if (!localtime_r(&time, &broken)) return "Invalid Date";
  static const char *weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (broken.tm_wday < 0 || broken.tm_wday > 6 || broken.tm_mon < 0 || broken.tm_mon > 11) {
    return "Invalid Date";
  }
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%s %s %02d %04d", weekdays[broken.tm_wday],
                months[broken.tm_mon], broken.tm_mday, broken.tm_year + 1900);
  return buffer;
}

std::string environmentBlock(const std::optional<Cwd> &cwd, const Environment &local) {
  if (!cwd || (!cwd->machine.has_value() && cwd->path == local.directory)) {
    return box({
        "  Working directory: " + local.directory,
        "  Workspace root folder: " + local.projectDirectory,
        "  Is directory a git repo: " + local.git,
        "  Platform: " + local.platform,
    });
  }
  if (hasTruthyMachine(cwd)) {
    const std::string &machine = *cwd->machine;
    return box({
        "  Working directory: " + cwd->path,
        "  Machine: " + machine,
        "  Commands and relative paths run on " + machine + ", not on this server.",
    });
  }
  return box({
      "  Working directory: " + cwd->path,
      "  Platform: " + local.platform,
  });
}

std::string preferTemporary(const std::string &path) {
  return "Prefer " + path +
         " over generic system temporary directories such as /tmp; it is pre-created and approved for "
         "external access.";
}

Environment localEnvironment(const location::Info &info, bool git, std::string platform) {
  return Environment{
      info.directory,
      info.project.directory,
      git ? "yes" : "no",
      std::move(platform),
  };
}

inst::List Service::load(std::optional<Cwd> cwd) const {
  const Environment local = environment;
  const std::string temporary = temporaryDirectory;

  inst::Definition<std::string> date{
      .key = "core/date",
      .read =
          [clock = now]() -> inst::ReadValue<std::string> {
        return dateString(clock());
      },
      .initial =
          [](const std::string &value) -> std::string {
        return "Today's date: " + value;
      },
      .changed =
          [](const std::string &, const std::string &value) -> std::optional<std::string> {
        return "Today's date is now: " + value;
      },
  };

  inst::Definition<std::string> environmentSource{
      .key = "core/environment",
      .read =
          [cwd, local]() -> inst::ReadValue<std::string> {
        return environmentBlock(cwd, local);
      },
      .initial =
          [](const std::string &value) -> std::string {
        return "Here is some useful information about the environment you are running in:\n" + value;
      },
      .changed =
          [](const std::string &, const std::string &value) -> std::optional<std::string> {
        return "The environment you are running in is now:\n" + value;
      },
  };

  const bool remote = hasTruthyMachine(cwd);
  inst::Definition<std::string> temporarySource{
      .key = "core/temp-dir",
      .read =
          [remote, temporary]() -> inst::ReadValue<std::string> {
        if (remote) return inst::removed;
        return temporary;
      },
      .initial =
          [](const std::string &path) -> std::string {
        return preferTemporary(path);
      },
      .changed =
          [](const std::string &, const std::string &path) -> std::optional<std::string> {
        return preferTemporary(path);
      },
      .removed =
          [](const std::string &path) -> std::optional<std::string> {
        return "The server temporary directory " + path +
               " no longer applies while running on another machine.";
      },
  };

  return inst::combine({
      inst::make(std::move(date)),
      inst::make(std::move(environmentSource)),
      inst::make(std::move(temporarySource)),
  });
}

}  // namespace lazycode::schema::builtins_instructions
