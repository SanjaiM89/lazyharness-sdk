#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::project {

using ID = project_id::ProjectID;
using AbsolutePath = std::string;

// A short VCS driver name such as "git".
bool isValidVcs(std::string_view value);

struct Current {
  ID id;
  AbsolutePath directory;
  AbsolutePath canonical;

  bool operator==(const Current &) const = default;
};

struct Icon {
  std::optional<std::string> url;
  std::optional<std::string> override_;
  std::optional<std::string> color;

  bool operator==(const Icon &) const = default;
};

struct Commands {
  // Startup script to run when creating a new workspace (worktree).
  std::optional<std::string> start;

  bool operator==(const Commands &) const = default;
};

struct Time {
  int64_t created = 0;
  int64_t updated = 0;
  int64_t active = 0;
  std::optional<int64_t> archived;

  bool operator==(const Time &) const = default;
};

struct Info {
  ID id;
  AbsolutePath canonical;
  std::optional<std::string> vcs;
  std::optional<std::string> name;
  std::optional<Icon> icon;
  std::optional<Commands> commands;
  Time time;
  std::vector<std::string> sandboxes;

  bool operator==(const Info &) const = default;
};

struct UpdateInput {
  ID projectID;
  std::optional<AbsolutePath> canonical;
  std::optional<std::string> name;
  std::optional<Icon> icon;
  std::optional<Commands> commands;

  bool operator==(const UpdateInput &) const = default;
};

// Core `project/schema.ts` struct pairing the VCS driver name with its store path.
struct Vcs {
  std::string type;
  AbsolutePath store;

  bool operator==(const Vcs &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::project

namespace lazycode::schema {

template <>
struct Codec<project::Icon> {
  static project::Icon decode(const Json &value);
  static Json encode(const project::Icon &value);
};

template <>
struct Codec<project::Commands> {
  static project::Commands decode(const Json &value);
  static Json encode(const project::Commands &value);
};

template <>
struct Codec<project::Time> {
  static project::Time decode(const Json &value);
  static Json encode(const project::Time &value);
};

template <>
struct Codec<project::Info> {
  static project::Info decode(const Json &value);
  static Json encode(const project::Info &value);
};

template <>
struct Codec<project::UpdateInput> {
  static project::UpdateInput decode(const Json &value);
  static Json encode(const project::UpdateInput &value);
};

template <>
struct Codec<project::Vcs> {
  static project::Vcs decode(const Json &value);
  static Json encode(const project::Vcs &value);
};

}  // namespace lazycode::schema
