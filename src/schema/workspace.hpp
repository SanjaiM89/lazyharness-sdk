#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"
#include "schema/workspace_event.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::workspace {

using ID = workspace_id::WorkspaceID;

// The workspace event module, as upstream re-exports it.
namespace event = workspace_event;

struct DestroyResult {
  // True when this request transitioned the workspace from existing to
  // destroyed.
  bool destroyed = false;

  bool operator==(const DestroyResult &) const = default;
};

// Smallest provider-owned JSON value required to reconnect to the same
// provider resource. Core stores it opaquely and hands it back.
using Binding = std::map<std::string, Json>;

struct Info {
  ID id;
  std::string provider;
  Binding binding;
  double createdAt = 0;
  double lastUsedAt = 0;

  bool operator==(const Info &) const = default;
};

struct NotFound {
  ID workspaceID;

  std::string message() const;

  bool operator==(const NotFound &) const = default;
};

struct CreateConflict {
  ID workspaceID;
  std::string provider;
  std::string existingProvider;

  bool operator==(const CreateConflict &) const = default;
};

struct ProviderError {
  std::optional<std::string> message;
  std::optional<Json> cause;

  bool operator==(const ProviderError &) const = default;
};

struct ProviderNotFound {
  std::string provider;

  bool operator==(const ProviderNotFound &) const = default;
};

using Error = std::variant<NotFound, CreateConflict, ProviderError, ProviderNotFound>;

}  // namespace lazycode::schema::workspace

namespace lazycode::schema {

template <>
struct Codec<workspace::DestroyResult> {
  static workspace::DestroyResult decode(const Json &value);
  static Json encode(const workspace::DestroyResult &value);
};

template <>
struct Codec<workspace::Info> {
  static workspace::Info decode(const Json &value);
  static Json encode(const workspace::Info &value);
};

template <>
struct Codec<workspace::Error> {
  static workspace::Error decode(const Json &value);
  static Json encode(const workspace::Error &value);
};

}  // namespace lazycode::schema
