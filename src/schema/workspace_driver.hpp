#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "schema/machine_identity.hpp"
#include "schema/workspace_provider.hpp"

namespace lazycode::schema::workspace::driver {

using Binding = provider::Binding;
using Error = provider::Error;
using ProviderNotFound = provider::ProviderNotFound;

// Legacy workspace drivers read the host identity from their runtime context.
// In this callback contract the narrowed identity is passed with each call, and
// its seed callback always refuses with Identity.InvalidKey.
struct IdentityService {
  std::function<Result<std::vector<uint8_t>, machine::identity::InvalidKey>()> publicKey;
  std::function<Result<std::vector<uint8_t>, machine::identity::InvalidKey>(std::span<const uint8_t>)> sign;
  std::function<Result<std::vector<uint8_t>, machine::identity::InvalidKey>()> seed;
};

struct CreateInput {
  workspace::ID workspaceID;
  IdentityService identity;
};

struct Created {
  Binding binding;

  bool operator==(const Created &) const = default;
};

using SaveBinding = provider::SaveBinding;

struct ConnectInput {
  workspace::ID workspaceID;
  Binding binding;
  SaveBinding saveBinding;
  IdentityService identity;
};

struct SuspendInput {
  workspace::ID workspaceID;
  Binding binding;
  SaveBinding saveBinding;
};

struct DestroyInput {
  workspace::ID workspaceID;
  std::optional<Binding> binding;
};

struct Interface {
  std::optional<provider::DriverOptions> options;
  std::function<Result<Created, Error>(const CreateInput &)> create;
  std::function<Result<std::shared_ptr<provider::Driver>, Error>(const ConnectInput &)> connect;
  std::function<Result<void, Error>(const SuspendInput &)> suspendForIdle;
  std::function<Result<void, Error>(const DestroyInput &)> destroy;
};

// Converts a host signer into the legacy runtime identity while ensuring the
// raw seed is never exposed to workspace driver code.
IdentityService restrictedIdentity(const provider::HostIdentity &hostIdentity);

// Adapts a legacy workspace driver to the provider contract.
provider::Interface toProvider(Interface driver);

Interface make(Interface driver);

struct Registry {
  std::function<Result<Interface, ProviderNotFound>(const std::string &)> get;
};

Registry registry(std::map<std::string, Interface> drivers);

}  // namespace lazycode::schema::workspace::driver
