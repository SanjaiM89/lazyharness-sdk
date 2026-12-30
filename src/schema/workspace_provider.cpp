#include "schema/workspace_provider.hpp"

#include <utility>

namespace lazycode::schema::workspace::provider {

Interface define(Interface provider) { return provider; }

Registry registry(std::map<std::string, Interface> providers) {
  auto table = std::make_shared<const std::map<std::string, Interface>>(std::move(providers));
  return Registry{[table](const std::string &name) -> Result<Interface, ProviderNotFound> {
    const auto found = table->find(name);
    if (found == table->end()) return Result<Interface, ProviderNotFound>::err(ProviderNotFound{name});
    return Result<Interface, ProviderNotFound>::ok(found->second);
  }};
}

}  // namespace lazycode::schema::workspace::provider
