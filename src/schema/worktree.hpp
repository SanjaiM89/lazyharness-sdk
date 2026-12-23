#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::worktree {

// Trimmed and non-empty.
using StrategyID = std::string;
std::optional<StrategyID> decodeStrategyID(std::string_view value);

using AbsolutePath = std::string;

struct CreateInput {
  project_id::ProjectID projectID;
  std::optional<AbsolutePath> from;
  std::optional<std::string> branch;
  // Parent directory for the new worktree.
  std::optional<AbsolutePath> directory;
  std::optional<std::string> name;

  bool operator==(const CreateInput &) const = default;
};

struct RemoveInput {
  project_id::ProjectID projectID;
  AbsolutePath directory;
  bool force = false;

  bool operator==(const RemoveInput &) const = default;
};

struct Info {
  AbsolutePath directory;

  bool operator==(const Info &) const = default;
};

struct Directory {
  AbsolutePath directory;
  std::optional<std::string> strategy;

  bool operator==(const Directory &) const = default;
};

struct ListEntry {
  AbsolutePath directory;
  enum class Type { root, worktree } type = Type::root;

  bool operator==(const ListEntry &) const = default;
};

struct OperationError {
  std::string message;
  std::optional<bool> forceRequired;

  bool operator==(const OperationError &) const = default;
};

using List = std::vector<Directory>;

// The project a session's directory belongs to after a worktree resolution,
// or nothing when the session is not affected.
struct Adopted {
  project_id::ProjectID projectID;
  std::optional<std::string> subpath;

  bool operator==(const Adopted &) const = default;
};

struct SessionPlace {
  project_id::ProjectID projectID;
  std::string directory;
  std::optional<std::string> workspaceID;
};

struct ResolvedData {
  project_id::ProjectID projectID;
  AbsolutePath directory;
  project_id::ProjectID previous;
  std::optional<std::vector<project_id::ProjectID>> adopted;
};

std::optional<Adopted> adopt(const SessionPlace &session, const ResolvedData &event);

namespace events {

const event::Definition &Updated();
const event::Definition &Resolved();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::worktree

namespace lazycode::schema {

template <>
struct Codec<worktree::OperationError> {
  static worktree::OperationError decode(const Json &value);
  static Json encode(const worktree::OperationError &value);
};

template <>
struct Codec<worktree::CreateInput> {
  static worktree::CreateInput decode(const Json &value);
  static Json encode(const worktree::CreateInput &value);
};

template <>
struct Codec<worktree::RemoveInput> {
  static worktree::RemoveInput decode(const Json &value);
  static Json encode(const worktree::RemoveInput &value);
};

template <>
struct Codec<worktree::Info> {
  static worktree::Info decode(const Json &value);
  static Json encode(const worktree::Info &value);
};

template <>
struct Codec<worktree::Directory> {
  static worktree::Directory decode(const Json &value);
  static Json encode(const worktree::Directory &value);
};

template <>
struct Codec<worktree::ListEntry> {
  static worktree::ListEntry decode(const Json &value);
  static Json encode(const worktree::ListEntry &value);
};

}  // namespace lazycode::schema
