#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::plugin {

using ID = std::string;

struct Builtin {};

struct Package {
  std::string target;
  std::optional<std::string> version;
  bool outdated = false;
  bool updating = false;

  bool operator==(const Package &) const = default;
};

struct Local {
  std::string path;

  bool operator==(const Local &) const = default;
};

struct Sdk {};

using Source = std::variant<Builtin, Package, Local, Sdk>;

struct Features {
  bool server = false;
  bool tui = false;
  bool rpc = false;
  // The package exports ./gui-experimental, the GUI entrypoint the desktop app
  // inspects.
  bool gui = false;

  bool operator==(const Features &) const = default;
};

// One UTF-8 source or asset file inside a Psychoscript ./gui-experimental
// plugin folder.
struct GuiFile {
  // Forward-slash path relative to the plugin directory.
  std::string path;
  // UTF-8 file contents.
  std::string content;

  bool operator==(const GuiFile &) const = default;
};

// A plugin's Psychoscript ./gui-experimental manifest descriptor.
struct GuiBundle {
  // Absolute path to the Psychoscript plugin directory containing plugin.toml.
  std::string directory;
  // Absolute path to the Psychoscript plugin.toml manifest.
  std::string manifest;
  // An opaque value that changes whenever the plugin, its options or its
  // manifest change.
  std::string revision;
  // The plugin's options from its opencode.json entry.
  std::map<std::string, Json> options;
  std::optional<std::vector<GuiFile>> files;
  // Error message when include=files could not include the folder.
  std::optional<std::string> filesError;

  bool operator==(const GuiBundle &) const = default;
};

enum class StateStatus { active, failed };
std::string_view toString(StateStatus value);

struct State {
  StateStatus status = StateStatus::active;
  // Only for failed.
  std::string error;
  std::optional<std::string> ref;

  bool operator==(const State &) const = default;
};

struct Info {
  std::optional<ID> id;
  Source source;
  Features features;
  State state;

  bool operator==(const Info &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::plugin

namespace lazycode::schema {

template <>
struct Codec<plugin::Source> {
  static plugin::Source decode(const Json &value);
  static Json encode(const plugin::Source &value);
};

template <>
struct Codec<plugin::Features> {
  static plugin::Features decode(const Json &value);
  static Json encode(const plugin::Features &value);
};

template <>
struct Codec<plugin::GuiFile> {
  static plugin::GuiFile decode(const Json &value);
  static Json encode(const plugin::GuiFile &value);
};

template <>
struct Codec<plugin::GuiBundle> {
  static plugin::GuiBundle decode(const Json &value);
  static Json encode(const plugin::GuiBundle &value);
};

template <>
struct Codec<plugin::State> {
  static plugin::State decode(const Json &value);
  static Json encode(const plugin::State &value);
};

template <>
struct Codec<plugin::Info> {
  static plugin::Info decode(const Json &value);
  static Json encode(const plugin::Info &value);
};

}  // namespace lazycode::schema
