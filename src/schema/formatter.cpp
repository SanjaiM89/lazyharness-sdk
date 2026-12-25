#include "schema/formatter.hpp"

#include <algorithm>
#include <exception>
#include <string_view>
#include <utility>

#include "schema/builtins_instructions.hpp"
#include "util/media.hpp"

namespace lazycode::schema::formatter {

struct Info::Impl {
  std::string name;
  std::vector<std::string> extensions;
  std::function<std::optional<Command>()> enabled;
  std::optional<std::map<std::string, std::string>> environment;
  // Upstream caches only successful command resolutions in its WeakMap; a
  // false result is resolved again on the next file.
  std::optional<Command> cached;
};

namespace {

state::Interface<Data, Editor>::Options stateOptions() {
  state::Interface<Data, Editor>::Options options;
  options.name = "formatter";
  options.initial = [] { return Data{}; };
  options.editor = [](Data &data) { return Editor(data); };
  return options;
}

// Node path.extname uses the server process platform, not the target path.
std::string hostExtname(const std::string &filepath) {
  const bool windows = builtins_instructions::platformName() == "win32";
  return util::media::PathFlavor(windows).extname(filepath);
}

Json commandJson(const Command &command) {
  Json out = Json::array();
  for (const std::string &argument : command) out.push_back(argument);
  return out;
}

// String.prototype.replace(pattern, replacement) with a string pattern: only
// the first occurrence is replaced, and `$` replacement patterns in the
// replacement string are expanded like JavaScript GetSubstitution.
std::string replaceFirst(const std::string &input, std::string_view pattern, const std::string &replacement) {
  if (pattern.empty()) return input;
  const std::size_t at = input.find(pattern);
  if (at == std::string::npos) return input;
  const std::size_t end = at + pattern.size();
  std::string replaced;
  for (std::size_t index = 0; index < replacement.size(); ++index) {
    const char character = replacement[index];
    if (character != '$' || index + 1 >= replacement.size()) {
      replaced += character;
      continue;
    }
    const char next = replacement[++index];
    switch (next) {
      case '$':
        replaced += '$';
        break;
      case '&':
        replaced.append(pattern);
        break;
      case '`':
        replaced.append(input.substr(0, at));
        break;
      case '\'':
        replaced.append(input.substr(end));
        break;
      default:
        replaced += '$';
        replaced += next;
        break;
    }
  }
  return input.substr(0, at) + replaced + input.substr(end);
}

}  // namespace

Info::Info(std::string name, std::vector<std::string> extensions, std::function<std::optional<Command>()> enabled,
           std::optional<std::map<std::string, std::string>> environment)
    : impl_(std::make_shared<Impl>(Impl{std::move(name), std::move(extensions), std::move(enabled),
                                        std::move(environment), std::nullopt})) {}

const std::string &Info::name() const { return impl_->name; }

const std::vector<std::string> &Info::extensions() const { return impl_->extensions; }

const std::optional<std::map<std::string, std::string>> &Info::environment() const { return impl_->environment; }

void Editor::set(Info formatter) {
  const auto found = std::find_if(data_->formatters.begin(), data_->formatters.end(),
                                  [&formatter](const Info &item) { return item.name() == formatter.name(); });
  if (found == data_->formatters.end()) {
    data_->formatters.push_back(std::move(formatter));
  } else {
    *found = std::move(formatter);
  }
}

void Editor::remove(const std::string &name) {
  data_->formatters.erase(std::remove_if(data_->formatters.begin(), data_->formatters.end(),
                                         [&name](const Info &item) { return item.name() == name; }),
                          data_->formatters.end());
}

Service::Service(std::string directory, RunProcess run, Logger log)
    : directory_(std::move(directory)),
      run_(std::move(run)),
      log_(std::move(log)),
      state_(state::create<Data, Editor>(stateOptions())) {}

state::Registration Service::transform(std::function<void(Editor &)> update) {
  return state_.transform(std::move(update));
}

void Service::reload() { state_.reload(); }

bool Service::file(const Target &target) {
  // A formatter is the server's own child, acting on the server's own disk.
  if (!target.local) return false;
  const std::string filepath = target.absolute;
  const std::string extension = hostExtname(filepath);

  const auto snapshot = state_.get();
  std::vector<Info> matching;
  for (const Info &formatter : snapshot->formatters) {
    if (std::find(formatter.extensions().begin(), formatter.extensions().end(), extension) !=
        formatter.extensions().end()) {
      matching.push_back(formatter);
    }
  }

  for (const Info &formatter : matching) {
    auto &impl = *formatter.impl_;
    std::optional<Command> enabled;
    if (impl.cached) {
      enabled = *impl.cached;
    } else {
      enabled = impl.enabled ? impl.enabled() : std::nullopt;
      if (enabled) impl.cached = *enabled;
    }
    if (!enabled) continue;

    Command command;
    command.reserve(enabled->size());
    for (const std::string &argument : *enabled) command.push_back(replaceFirst(argument, "$FILE", filepath));

    if (log_) {
      log_(LogEntry{"info", "formatting file",
                    Json{{"file", filepath}, {"command", commandJson(command)}}});
    }

    ProcessResult result;
    try {
      result = run_(ProcessRequest{command, directory_, formatter.environment()});
    } catch (const std::exception &error) {
      result.failed = true;
      result.error = error.what();
    } catch (...) {
      result.failed = true;
      result.error = "unknown";
    }

    if (result.failed) {
      if (log_) {
        log_(LogEntry{"error", "failed to format file",
                      Json{{"file", filepath}, {"command", commandJson(command)}, {"error", result.error}}});
      }
      continue;
    }
    if (result.exitCode == 0) return true;
    if (log_) {
      log_(LogEntry{"error", "formatter exited unsuccessfully",
                    Json{{"file", filepath}, {"command", commandJson(command)}, {"exitCode", result.exitCode}}});
    }
  }
  return false;
}

}  // namespace lazycode::schema::formatter
