#include "schema/workspace_driver.hpp"

#include <utility>

namespace lazycode::schema::workspace::driver {

IdentityService restrictedIdentity(const provider::HostIdentity &hostIdentity) {
  return IdentityService{
      hostIdentity.publicKey,
      hostIdentity.sign,
      []() -> Result<std::vector<uint8_t>, machine::identity::InvalidKey> {
        return Result<std::vector<uint8_t>, machine::identity::InvalidKey>::err(
            machine::identity::InvalidKey{"workspace", "seed is not exposed to workspace drivers"});
      },
  };
}

provider::Interface toProvider(Interface driver) {
  provider::Interface out;
  if (driver.options) out.options = driver.options;
  out.create = [driver](const provider::CreateInput &input) -> Result<provider::Created, Error> {
    const CreateInput legacy{input.workspaceID, restrictedIdentity(input.hostIdentity)};
    auto result = driver.create(legacy);
    if (!result) return Result<provider::Created, Error>::err(result.error());
    return Result<provider::Created, Error>::ok(provider::Created{result.value().binding});
  };
  out.connect = [driver](const provider::ConnectInput &input) -> Result<std::shared_ptr<provider::Driver>, Error> {
    const ConnectInput legacy{input.workspaceID, input.binding, input.saveBinding,
                              restrictedIdentity(input.hostIdentity)};
    return driver.connect(legacy);
  };
  out.suspendForIdle = [driver](const provider::SuspendInput &input) -> Result<void, Error> {
    const SuspendInput legacy{input.workspaceID, input.binding, input.saveBinding};
    return driver.suspendForIdle(legacy);
  };
  out.destroy = [driver](const provider::DestroyInput &input) -> Result<void, Error> {
    const DestroyInput legacy{input.workspaceID, input.binding};
    return driver.destroy(legacy);
  };
  return out;
}

Interface make(Interface driver) { return driver; }

Registry registry(std::map<std::string, Interface> drivers) {
  auto table = std::make_shared<const std::map<std::string, Interface>>(std::move(drivers));
  return Registry{[table](const std::string &name) -> Result<Interface, ProviderNotFound> {
    const auto found = table->find(name);
    if (found == table->end()) return Result<Interface, ProviderNotFound>::err(ProviderNotFound{name});
    return Result<Interface, ProviderNotFound>::ok(found->second);
  }};
}

}  // namespace lazycode::schema::workspace::driver
