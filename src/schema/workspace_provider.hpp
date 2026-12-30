#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "schema/machine_identity.hpp"
#include "schema/workspace.hpp"
#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::schema::workspace::provider {

using Binding = workspace::Binding;
using Error = workspace::ProviderError;
using ProviderNotFound = workspace::ProviderNotFound;

// Narrow host-identity capability passed to providers: reads the home public
// key and signs handshakes. The raw seed is deliberately absent.
struct HostIdentity {
  std::function<Result<std::vector<uint8_t>, machine::identity::InvalidKey>()> publicKey;
  std::function<Result<std::vector<uint8_t>, machine::identity::InvalidKey>(std::span<const uint8_t>)> sign;
};

// Static environment defaults known before connecting, so callers can read
// them without waking a cold workspace.
struct DriverOptions {
  std::optional<util::media::PathFlavor> path;
  std::optional<bool> caseInsensitive;
  std::optional<std::string> shell;
  std::function<Result<std::optional<std::string>, Json>()> home;
  std::function<Result<std::string, Json>()> rg;

  bool operator==(const DriverOptions &other) const {
    return path == other.path && caseInsensitive == other.caseInsensitive && shell == other.shell;
  }
};

// A connected environment backend. Concrete environment drivers attach their
// process and file primitives to this handle.
struct Driver {
  DriverOptions options;

  virtual ~Driver() = default;
};

struct CreateInput {
  workspace::ID workspaceID;
  HostIdentity hostIdentity;
};

struct Created {
  Binding binding;

  bool operator==(const Created &) const = default;
};

using SaveBinding = std::function<Result<void, Error>(const Binding &)>;

struct ConnectInput {
  workspace::ID workspaceID;
  Binding binding;
  SaveBinding saveBinding;
  HostIdentity hostIdentity;
};

struct SuspendInput {
  workspace::ID workspaceID;
  Binding binding;
  SaveBinding saveBinding;
};

struct DestroyInput {
  workspace::ID workspaceID;
  // Empty when no binding was persisted: never provisioned, or provisioning
  // was interrupted before it was saved.
  std::optional<Binding> binding;
};

struct Interface {
  std::optional<DriverOptions> options;
  std::function<Result<Created, Error>(const CreateInput &)> create;
  std::function<Result<std::shared_ptr<Driver>, Error>(const ConnectInput &)> connect;
  std::function<Result<void, Error>(const SuspendInput &)> suspendForIdle;
  std::function<Result<void, Error>(const DestroyInput &)> destroy;
};

// Identity helper for provider definitions; the returned contract keeps every
// callback and option unchanged.
Interface define(Interface provider);

struct Registry {
  std::function<Result<Interface, ProviderNotFound>(const std::string &)> get;
};

// Looks up providers by exact own key. Inherited object names such as
// "constructor", "toString" and "__proto__" are never resolved.
Registry registry(std::map<std::string, Interface> providers);

}  // namespace lazycode::schema::workspace::provider
