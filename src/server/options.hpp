#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::server {

using Json = lazycode::schema::Json;

// An embedder fetch callable (upstream `LayerNodePlatform.Fetch`).
using Fetch = std::function<void()>;

struct AppInfo {
  std::optional<std::string> name;
  std::optional<std::string> version;
  std::optional<std::string> channel;

  bool operator==(const AppInfo &) const = default;
};

struct DatabaseOptions {
  std::optional<std::string> path;

  bool operator==(const DatabaseOptions &) const = default;
};

struct EventsOptions {
  std::optional<bool> persist;

  bool operator==(const EventsOptions &) const = default;
};

struct ModelsOptions {
  std::optional<std::string> url;
  std::optional<std::string> file;
  std::optional<bool> fetch;
  std::optional<bool> snapshot;

  bool operator==(const ModelsOptions &) const = default;
};

struct ConfigOptions {
  std::optional<std::string> directory;
  std::optional<bool> project;
  std::optional<bool> claude;
  std::optional<std::string> file;
  std::optional<std::string> content;

  bool operator==(const ConfigOptions &) const = default;
};

struct InstructionsOptions {
  std::optional<bool> claude;

  bool operator==(const InstructionsOptions &) const = default;
};

struct WindowsOptions {
  std::optional<std::string> gitbash;

  bool operator==(const WindowsOptions &) const = default;
};

struct FsOptions {
  std::optional<bool> filewatcher;
  std::optional<bool> fff;

  bool operator==(const FsOptions &) const = default;
};

// The application runtime options, plus the HTTP listener settings.
struct ServerOptions {
  std::optional<AppInfo> app;
  std::optional<DatabaseOptions> database;
  // PersistentPty.Options; kept as the decoded record until that core service
  // is ported.
  std::optional<Json> pty;
  std::optional<EventsOptions> events;
  std::optional<ModelsOptions> models;
  std::optional<Fetch> fetch;
  std::optional<ConfigOptions> config;
  std::optional<InstructionsOptions> instructions;
  std::optional<WindowsOptions> windows;
  std::optional<FsOptions> fs;
  // HTTP listener options.
  std::optional<std::string> hostname;
  std::optional<int> port;
  std::optional<std::string> password;
  std::optional<std::vector<std::string>> cors;
  // Swaps the service graph for the simulation backend.
  std::optional<bool> simulation;
};

// Decodes and validates the options record. Unknown keys are ignored, like
// Effect Schema.Struct. A JSON `fetch` value is rejected because only an
// embedder callable is accepted; use the overload below to supply one.
std::optional<ServerOptions> decodeServerOptions(const Json &input);
std::optional<ServerOptions> decodeServerOptions(const Json &input, const Fetch &fetch);

}  // namespace lazycode::server
