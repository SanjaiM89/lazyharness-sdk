#include "schema/config_identity_plugin.hpp"

#include <variant>

#include "schema/identity.hpp"

namespace lazycode::schema::config_identity_plugin {

std::vector<std::string> apply(const std::vector<config::Entry> &entries, Editor &editor) {
  const identity::Identities identities = identity::configured(entries);
  const identity::ProviderMap providers = identity::providers(entries);
  std::vector<std::string> marked;

  for (const auto &[providerID, provider] : providers) {
    const auto found = identities.find(provider.identity);
    if (found == identities.end()) continue;

    if (editor.identity) editor.identity(providerID);
    marked.push_back(providerID);

    const auto *oidc = std::get_if<config::identity::Oidc>(&found->second);
    if (!oidc) continue;

    if (editor.update) {
      editor.update(providerID, [&](Integration &integration) {
        if (provider.name) integration.name = *provider.name;
      });
    }
    if (editor.methodUpdate) {
      editor.methodUpdate(SignIn{providerID, provider.identity, *oidc, true}, true);
    }
  }
  return marked;
}

}  // namespace lazycode::schema::config_identity_plugin
