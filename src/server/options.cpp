#include "server/options.hpp"

#include <cmath>
#include <map>

namespace lazycode::server {
namespace {

bool readString(const Json &input, const char *key, std::optional<std::string> &out) {
  const auto found = input.find(key);
  if (found == input.end()) return true;
  if (!found->is_string()) return false;
  out = found->get<std::string>();
  return true;
}

bool readBool(const Json &input, const char *key, std::optional<bool> &out) {
  const auto found = input.find(key);
  if (found == input.end()) return true;
  if (!found->is_boolean()) return false;
  out = found->get<bool>();
  return true;
}

// Returns false when the key is present but not an object.
bool objectField(const Json &input, const char *key, std::optional<Json> &out) {
  const auto found = input.find(key);
  if (found == input.end()) return true;
  if (!found->is_object()) return false;
  out = *found;
  return true;
}

bool decodeApp(const Json &value, AppInfo &out) {
  if (!value.is_object()) return false;
  return readString(value, "name", out.name) && readString(value, "version", out.version) &&
         readString(value, "channel", out.channel);
}

bool decodeEvents(const Json &value, EventsOptions &out) {
  if (!value.is_object()) return false;
  return readBool(value, "persist", out.persist);
}

bool decodeConfig(const Json &value, ConfigOptions &out) {
  if (!value.is_object()) return false;
  return readString(value, "directory", out.directory) && readBool(value, "project", out.project) &&
         readBool(value, "claude", out.claude) && readString(value, "file", out.file) &&
         readString(value, "content", out.content);
}

bool decodeModels(const Json &value, ModelsOptions &out) {
  if (!value.is_object()) return false;
  return readString(value, "url", out.url) && readString(value, "file", out.file) &&
         readBool(value, "fetch", out.fetch) && readBool(value, "snapshot", out.snapshot);
}

bool decodeInstructions(const Json &value, InstructionsOptions &out) {
  if (!value.is_object()) return false;
  return readBool(value, "claude", out.claude);
}

bool decodeWindows(const Json &value, WindowsOptions &out) {
  if (!value.is_object()) return false;
  return readString(value, "gitbash", out.gitbash);
}

bool decodeFs(const Json &value, FsOptions &out) {
  if (!value.is_object()) return false;
  return readBool(value, "filewatcher", out.filewatcher) && readBool(value, "fff", out.fff);
}

}  // namespace

std::optional<ServerOptions> decodeServerOptions(const Json &input) {
  if (!input.is_object()) return std::nullopt;
  ServerOptions out;

  if (const auto found = input.find("fetch"); found != input.end()) return std::nullopt;

  if (const auto found = input.find("app"); found != input.end()) {
    AppInfo app;
    if (!decodeApp(*found, app)) return std::nullopt;
    out.app = std::move(app);
  }
  if (const auto found = input.find("database"); found != input.end()) {
    if (!found->is_object()) return std::nullopt;
    DatabaseOptions database;
    if (!readString(*found, "path", database.path)) return std::nullopt;
    out.database = std::move(database);
  }
  if (const auto found = input.find("events"); found != input.end()) {
    EventsOptions events;
    if (!decodeEvents(*found, events)) return std::nullopt;
    out.events = std::move(events);
  }
  if (const auto found = input.find("models"); found != input.end()) {
    ModelsOptions models;
    if (!decodeModels(*found, models)) return std::nullopt;
    out.models = std::move(models);
  }
  if (!objectField(input, "pty", out.pty)) return std::nullopt;
  if (const auto found = input.find("config"); found != input.end()) {
    ConfigOptions config;
    if (!decodeConfig(*found, config)) return std::nullopt;
    out.config = std::move(config);
  }
  if (const auto found = input.find("instructions"); found != input.end()) {
    InstructionsOptions instructions;
    if (!decodeInstructions(*found, instructions)) return std::nullopt;
    out.instructions = std::move(instructions);
  }
  if (const auto found = input.find("windows"); found != input.end()) {
    WindowsOptions windows;
    if (!decodeWindows(*found, windows)) return std::nullopt;
    out.windows = std::move(windows);
  }
  if (const auto found = input.find("fs"); found != input.end()) {
    FsOptions fs;
    if (!decodeFs(*found, fs)) return std::nullopt;
    out.fs = std::move(fs);
  }

  if (!readString(input, "hostname", out.hostname)) return std::nullopt;
  if (!readString(input, "password", out.password)) return std::nullopt;
  if (const auto found = input.find("port"); found != input.end()) {
    if (!found->is_number()) return std::nullopt;
    const double port = found->get<double>();
    if (!std::isfinite(port) || std::floor(port) != port || port < 0 || port > 65535) return std::nullopt;
    out.port = static_cast<int>(port);
  }
  if (const auto found = input.find("cors"); found != input.end()) {
    if (!found->is_array()) return std::nullopt;
    std::vector<std::string> cors;
    for (const auto &item : *found) {
      if (!item.is_string()) return std::nullopt;
      cors.push_back(item.get<std::string>());
    }
    out.cors = std::move(cors);
  }
  if (!readBool(input, "simulation", out.simulation)) return std::nullopt;
  return out;
}

std::optional<ServerOptions> decodeServerOptions(const Json &input, const Fetch &fetch) {
  auto out = decodeServerOptions(input);
  if (!out) return std::nullopt;
  out->fetch = fetch;
  return out;
}

}  // namespace lazycode::server
