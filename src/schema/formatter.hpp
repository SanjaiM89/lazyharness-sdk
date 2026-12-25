#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/state.hpp"

namespace lazycode::schema::formatter {

using Command = std::vector<std::string>;

// One configured formatter. Copies share identity so a resolved command stays
// cached for that formatter, while rebuilding State creates a fresh Info whose
// command is resolved again.
class Info {
 public:
  Info(std::string name, std::vector<std::string> extensions,
       std::function<std::optional<Command>()> enabled,
       std::optional<std::map<std::string, std::string>> environment = std::nullopt);

  [[nodiscard]] const std::string &name() const;
  [[nodiscard]] const std::vector<std::string> &extensions() const;
  [[nodiscard]] const std::optional<std::map<std::string, std::string>> &environment() const;

 private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
  friend class Service;
};

struct Data {
  std::vector<Info> formatters;
};

// The State editor exposed through Service::transform. `set` replaces a
// formatter with the same name in place or appends a new one; `remove` drops
// every formatter with that name.
class Editor {
 public:
  explicit Editor(Data &data) : data_(&data) {}

  void set(Info formatter);
  void remove(const std::string &name);

 private:
  Data *data_;
};

// What the server formatter runs against: the resolved absolute file path and
// whether that file is on the server's own disk.
struct Target {
  std::string absolute;
  bool local = true;
};

struct ProcessRequest {
  Command command;
  std::string cwd;
  std::optional<std::map<std::string, std::string>> environment;
};

struct ProcessResult {
  // Spawn failure, matching a rejected processes.run; exitCode is then unused.
  bool failed = false;
  std::string error;
  int exitCode = 0;
};

using RunProcess = std::function<ProcessResult(const ProcessRequest &)>;

struct LogEntry {
  std::string level;
  std::string message;
  Json fields;
};

using Logger = std::function<void(const LogEntry &)>;

// Portable Formatter service: the `formatter` State plus the file formatting
// decision. `enabled` callbacks, process execution and logging are injected;
// config plugin wiring, Location/service layers and Effect fibers remain
// runtime wiring.
class Service {
 public:
  Service(std::string directory, RunProcess run, Logger log = {});

  // Registers an editor transform. The returned registration disposes it like
  // the Scope finalizer around Formatter.transform.
  state::Registration transform(std::function<void(Editor &)> update);

  // Rebuilds State, replaying transforms so newly created formatters resolve
  // their commands again.
  void reload();

  // Runs the first matching formatter that exits 0. Formatters for a
  // non-local target are never run.
  bool file(const Target &target);

 private:
  std::string directory_;
  RunProcess run_;
  Logger log_;
  state::Interface<Data, Editor> state_;
};

}  // namespace lazycode::schema::formatter
