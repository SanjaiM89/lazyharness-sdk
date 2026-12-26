#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/config_identity_plugin.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_identity_plugin;

namespace {

std::vector<config::Entry> decodeEntries(const Json &documents) {
  auto decoded = decode<std::vector<config::Entry>>(documents);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

Json oidcIdentity(const std::string &name, const std::string &issuer = "https://sso.acme.test") {
  return Json{{"type", "oidc"},
              {"name", name},
              {"issuer", issuer},
              {"client_id", "opencode"},
              {"scope", "openid offline_access"}};
}

Json commandIdentity(const std::string &name) {
  return Json{{"type", "command"}, {"name", name}, {"command", Json::array({"vault", "token"})}};
}

struct RecordingEditor {
  std::map<std::string, Integration> integrations;
  std::vector<std::string> order;
  std::vector<std::pair<SignIn, bool>> methods;
  std::vector<std::pair<std::string, std::string>> names;

  Editor editor() {
    return Editor{
        [this](const std::string &integrationID) {
          order.push_back("identity:" + integrationID);
          integrations.try_emplace(integrationID, Integration{"Initial " + integrationID});
        },
        [this](const std::string &integrationID, const std::function<void(Integration &)> &update) {
          order.push_back("update:" + integrationID);
          update(integrations.at(integrationID));
          names.emplace_back(integrationID, integrations.at(integrationID).name);
        },
        [this](const SignIn &signIn, bool first) {
          order.push_back("method:" + signIn.integrationID + ":" + signIn.id);
          methods.emplace_back(signIn, first);
        },
    };
  }
};

Json providerInfo(const std::string &name, const std::string &identity) {
  return Json{{"name", name}, {"identity", identity}};
}

Json providerInfoWithoutName(const std::string &identity) { return Json{{"identity", identity}}; }

Json documentInfo(Json info) { return Json{{"type", "document"}, {"info", std::move(info)}}; }

Json identityInfo(Json identities, Json providers) {
  return Json{{"identities", std::move(identities)}, {"providers", std::move(providers)}};
}

}  // namespace

TEST_CASE("config identity plugin marks provider integrations and inserts oidc sign-in first",
          "[config-identity-plugin]") {
  const Json identities = Json{{"acme", oidcIdentity("Acme SSO")}, {"vault", commandIdentity("Vault")}};
  const Json providers = Json{{"acme-ai", providerInfo("Acme AI", "acme")},
                              {"acme-unnamed", providerInfoWithoutName("acme")},
                              {"plain", Json{{"name", "Plain"}}},
                              {"ghost", providerInfo("Ghost", "missing")},
                              {"vault-ai", providerInfo("Vault AI", "vault")}};
  const Json renamed = Json{{"acme", oidcIdentity("Acme Renamed", "https://idp2.test")}};
  const auto entries = decodeEntries(
      Json::array({documentInfo(identityInfo(identities, providers)), documentInfo(Json{{"identities", renamed}})}));

  RecordingEditor recording;
  Editor editor = recording.editor();
  const std::vector<std::string> marked = apply(entries, editor);

  // Providers are visited in sorted ID order, and a provider whose identity is not configured is skipped.
  CHECK(marked == std::vector<std::string>{"acme-ai", "acme-unnamed", "vault-ai"});
  CHECK(recording.order ==
        std::vector<std::string>{"identity:acme-ai", "update:acme-ai", "method:acme-ai:acme",
                                 "identity:acme-unnamed", "update:acme-unnamed", "method:acme-unnamed:acme",
                                 "identity:vault-ai"});

  // OIDC updates the integration name only when the provider supplies one.
  CHECK(recording.names ==
        std::vector<std::pair<std::string, std::string>>{{"acme-ai", "Acme AI"},
                                                         {"acme-unnamed", "Initial acme-unnamed"}});

  REQUIRE(recording.methods.size() == 2);
  for (const auto &[signIn, first] : recording.methods) {
    CHECK(first == true);
    CHECK(signIn.required == true);
    CHECK(signIn.id == "acme");
    CHECK(signIn.identity.name == "Acme Renamed");
    CHECK(signIn.identity.issuer == "https://idp2.test");
  }
  CHECK(recording.methods[0].first.integrationID == "acme-ai");
  CHECK(recording.methods[1].first.integrationID == "acme-unnamed");

  // Command identities connect providers to the identity but need no sign-in method.
  CHECK(recording.integrations.at("vault-ai").name == "Initial vault-ai");
  CHECK(recording.integrations.find("ghost") == recording.integrations.end());
  CHECK(recording.integrations.find("plain") == recording.integrations.end());
}

TEST_CASE("config identity plugin leaves a provider untouched when the identity is defined later without one",
          "[config-identity-plugin]") {
  const auto entries = decodeEntries(Json::array({
      documentInfo(Json{{"providers", Json{{"solo", providerInfo("Solo", "missing")}}}}),
      documentInfo(Json{{"identities", Json{{"other", commandIdentity("Other")}}}}),
  }));

  RecordingEditor recording;
  Editor editor = recording.editor();
  CHECK(apply(entries, editor).empty());
  CHECK(recording.order.empty());
  CHECK(recording.methods.empty());
}
