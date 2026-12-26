#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/identity.hpp"

namespace lazycode::schema::config_identity_plugin {

inline constexpr std::string_view PLUGIN_ID = "opencode.config.identity";

// The integration fields this plugin updates. Upstream's editor.update passes
// the whole Integration.Info; this plugin only writes its name.
struct Integration {
  std::string name;
};

// Inputs to Identity.signIn for a provider that uses an oidc identity. The
// OAuth implementation built from these inputs (authorize/refresh/status and
// credential labeling) belongs to identity.ts's unported runtime.
struct SignIn {
  std::string integrationID;
  std::string id;
  config::identity::Oidc identity;
  bool required = true;

  bool operator==(const SignIn &) const = default;
};

struct Editor {
  std::function<void(const std::string &integrationID)> identity;
  std::function<void(const std::string &integrationID, const std::function<void(Integration &)> &update)> update;
  std::function<void(const SignIn &signIn, bool first)> methodUpdate;
};

// Applies loaded config documents to the integration editor. For every
// provider naming a configured identity, the provider's integration is marked
// as using that identity. An oidc identity also updates the integration name
// when the provider names one and inserts the identity sign-in method first;
// command identities need no sign-in and stop after marking the integration.
std::vector<std::string> apply(const std::vector<config::Entry> &entries, Editor &editor);

}  // namespace lazycode::schema::config_identity_plugin
