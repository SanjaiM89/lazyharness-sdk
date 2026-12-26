#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/config_policy_plugin.hpp"
#include "schema/credential.hpp"
#include "schema/managed_policy.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::config_policy_plugin;
using config::policy::Action;
using config::policy::Effect;

namespace {

config::policy::Statement statement(Action action, std::string resource, Effect effect) {
  return config::policy::Statement{.action = action, .resource = std::move(resource), .effect = effect};
}

config::Document documentWith(std::vector<config::policy::Statement> policies) {
  config::Document document;
  document.info.policies = std::move(policies);
  return document;
}

managed_policy::Document orgPolicy(std::vector<config::policy::Statement> policies,
                                   std::optional<std::string> organization) {
  return managed_policy::Document{.document = documentWith(std::move(policies)),
                                  .integration = true,
                                  .organization = std::move(organization)};
}

managed_policy::Document plainDocument(std::vector<config::policy::Statement> policies) {
  return managed_policy::Document{.document = documentWith(std::move(policies)),
                                  .integration = false,
                                  .organization = std::nullopt};
}

struct Catalog {
  std::vector<ProviderRecord> providers;
  std::vector<std::string> websearch;
  std::vector<std::string> mcp;
  std::vector<std::string> skills;

  Editors editors() {
    return Editors{
        ProviderEditor{
            [this] { return providers; },
            [this](const std::string &id) {
              std::erase_if(providers, [&](const ProviderRecord &record) { return record.id == id; });
            },
        },
        WebSearchEditor{
            [this] { return websearch; },
            [this](const std::string &id) { std::erase(websearch, id); },
        },
        McpEditor{
            [this] { return mcp; },
            [this](const std::string &name) { std::erase(mcp, name); },
        },
        SkillEditor{
            [this] { return skills; },
            [this](const std::string &id) { std::erase(skills, id); },
        },
    };
  }

  std::vector<std::string> providerIds() const {
    std::vector<std::string> ids;
    for (const auto &record : providers) ids.push_back(record.id);
    return ids;
  }
};

struct Evaluation {
  permission::Effect effect;
  std::optional<std::string> message;

  bool operator==(const Evaluation &) const = default;
};

Evaluation evaluate(const std::vector<managed_policy::Statement> &statements, const std::string &action,
                    std::vector<std::string> resources, permission::Effect fallback = permission::Effect::allow) {
  const auto decision = managed_policy::toolPolicy(
      statements, managed_policy::ToolRequest{.action = action, .resources = std::move(resources)}, {});
  if (decision && decision->effect == permission::Effect::deny) {
    return Evaluation{.effect = permission::Effect::deny, .message = decision->message};
  }
  return Evaluation{.effect = fallback, .message = std::nullopt};
}

credential::Entry consoleCredential(const std::string &org) {
  credential::OAuth oauth;
  oauth.methodID = "device";
  oauth.refresh = "refresh";
  oauth.access = "access";
  oauth.expires = 9007199254740991;
  oauth.metadata = credential::Metadata{{"accountID", "acc_personal"}, {"orgID", org}};
  return credential::Entry{.id = "cred_" + org,
                           .integrationID = "opencode",
                           .label = "Console",
                           .active = true,
                           .value = std::move(oauth)};
}

}  // namespace

TEST_CASE("config policy plugin filters providers, web search, MCP and skills by ordered policies",
          "[config-policy-plugin]") {
  const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
      plainDocument({
          statement(Action::providerUse, "*", Effect::deny),
          statement(Action::providerUse, "anthropic", Effect::allow),
          statement(Action::providerUse, "company-*", Effect::allow),
          statement(Action::websearchUse, "*", Effect::deny),
          statement(Action::websearchUse, "exa", Effect::allow),
          statement(Action::mcpUse, "remote-*", Effect::deny),
          statement(Action::skillUse, "*", Effect::deny),
          statement(Action::skillUse, "deploy", Effect::allow),
      }),
  });

  Catalog catalog{
      .providers =
          {
              ProviderRecord{.id = "openai", .integrationID = std::nullopt, .activation = "enabled"},
              ProviderRecord{.id = "anthropic", .integrationID = std::nullopt, .activation = "enabled"},
              ProviderRecord{.id = "company-internal", .integrationID = std::nullopt, .activation = std::nullopt},
              ProviderRecord{.id = "other", .integrationID = std::nullopt, .activation = std::nullopt},
          },
      .websearch = {"opencode", "exa", "acme-search"},
      .mcp = {"docs", "remote-git"},
      .skills = {"deploy", "review"},
  };

  const std::map<std::string, std::optional<std::string>> accounts;
  const std::map<std::string, std::string> suppliers;
  Editors editors = catalog.editors();
  const std::vector<std::string> denied = apply(statements, accounts, suppliers, editors);

  // Only explicitly enabled providers are reported for debug logging.
  CHECK(denied == std::vector<std::string>{"openai"});
  CHECK(catalog.providerIds() == std::vector<std::string>{"anthropic", "company-internal"});
  CHECK(catalog.websearch == std::vector<std::string>{"exa"});
  CHECK(catalog.mcp == std::vector<std::string>{"docs"});
  CHECK(catalog.skills == std::vector<std::string>{"deploy"});
}

TEST_CASE("config policy plugin requires the matching integration account and honors organization precedence",
          "[config-policy-plugin]") {
  const std::string orgID = "org_01M3CAP8H43Z49CER6NT0Y3ZF1";
  const std::vector<config::policy::Statement> lockdown = {
      statement(Action::integrationConnect, "*", Effect::deny),
      statement(Action::integrationConnect, "opencode", Effect::allow),
      statement(Action::integrationUse, "*", Effect::deny),
      statement(Action::integrationUse, "opencode#" + orgID, Effect::allow),
  };

  const auto catalogProviders = [] {
    return std::vector<ProviderRecord>{
        ProviderRecord{.id = "opencode", .integrationID = std::nullopt, .activation = "enabled"},
        ProviderRecord{.id = "anthropic", .integrationID = std::nullopt, .activation = "enabled"},
        ProviderRecord{.id = "my-llm", .integrationID = std::nullopt, .activation = "enabled"},
        ProviderRecord{.id = "acme-gateway", .integrationID = "opencode", .activation = "enabled"},
    };
  };

  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{orgPolicy(lockdown, "Acme")});
    Catalog catalog{.providers = catalogProviders(), .websearch = {"opencode", "exa"}, .mcp = {}, .skills = {}};
    const std::map<std::string, std::optional<std::string>> accounts = {{"opencode", "org_personal"}};
    const std::map<std::string, std::string> suppliers;
    Editors editors = catalog.editors();
    const std::vector<std::string> denied = apply(statements, accounts, suppliers, editors);

    CHECK(denied == std::vector<std::string>{"opencode", "anthropic", "my-llm", "acme-gateway"});
    CHECK(catalog.providerIds().empty());
    CHECK(catalog.websearch.empty());
  }

  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{orgPolicy(lockdown, "Acme")});
    Catalog catalog{.providers = catalogProviders(), .websearch = {"opencode", "exa"}, .mcp = {}, .skills = {}};
    const std::map<std::string, std::optional<std::string>> accounts = {{"opencode", orgID}};
    const std::map<std::string, std::string> suppliers;
    Editors editors = catalog.editors();
    const std::vector<std::string> denied = apply(statements, accounts, suppliers, editors);

    CHECK(denied == std::vector<std::string>{"anthropic", "my-llm"});
    CHECK(catalog.providerIds() == std::vector<std::string>{"opencode", "acme-gateway"});
    CHECK(catalog.websearch == std::vector<std::string>{"opencode"});
  }

  // A bare integration allow names account-less use only; a connected account needs `#<account>` or `#*`.
  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        plainDocument({
            statement(Action::integrationUse, "*", Effect::deny),
            statement(Action::integrationUse, "anthropic", Effect::allow),
            statement(Action::integrationUse, "opencode", Effect::allow),
        }),
    });
    Catalog catalog{.providers = catalogProviders(), .websearch = {}, .mcp = {}, .skills = {}};
    const std::map<std::string, std::optional<std::string>> accounts = {{"opencode", "org_other"}};
    const std::map<std::string, std::string> suppliers;
    Editors editors = catalog.editors();
    apply(statements, accounts, suppliers, editors);
    CHECK(catalog.providerIds() == std::vector<std::string>{"anthropic"});
  }

  // Organization provider statements load before authored documents and therefore override them; an
  // organization allow can also restore a provider the user denied.
  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        orgPolicy(
            {
                statement(Action::providerUse, "*", Effect::deny),
                statement(Action::providerUse, "opencode", Effect::allow),
            },
            "Acme"),
        plainDocument({statement(Action::providerUse, "anthropic", Effect::allow)}),
    });
    Catalog catalog{
        .providers =
            {
                ProviderRecord{.id = "openai", .integrationID = std::nullopt, .activation = "enabled"},
                ProviderRecord{.id = "anthropic", .integrationID = std::nullopt, .activation = "enabled"},
                ProviderRecord{.id = "opencode", .integrationID = std::nullopt, .activation = "enabled"},
            },
        .websearch = {},
        .mcp = {},
        .skills = {},
    };
    const std::map<std::string, std::optional<std::string>> accounts;
    const std::map<std::string, std::string> suppliers;
    Editors editors = catalog.editors();
    apply(statements, accounts, suppliers, editors);
    CHECK(catalog.providerIds() == std::vector<std::string>{"opencode"});
  }

  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        orgPolicy({statement(Action::providerUse, "openai", Effect::allow)}, "Acme"),
        plainDocument({statement(Action::providerUse, "openai", Effect::deny)}),
    });
    Catalog catalog{
        .providers = {ProviderRecord{.id = "openai", .integrationID = std::nullopt, .activation = "enabled"}},
        .websearch = {},
        .mcp = {},
        .skills = {},
    };
    const std::map<std::string, std::optional<std::string>> accounts;
    const std::map<std::string, std::string> suppliers;
    Editors editors = catalog.editors();
    apply(statements, accounts, suppliers, editors);
    CHECK(catalog.providerIds() == std::vector<std::string>{"openai"});
  }
}

TEST_CASE("config policy plugin decides a well-known origin's providers by the origin", "[config-policy-plugin]") {
  const std::string origin = "https://ai.acme.com";
  for (const Effect effect : {Effect::allow, Effect::deny}) {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        plainDocument({
            statement(Action::integrationUse, "*", Effect::deny),
            statement(Action::integrationUse, origin, effect),
        }),
    });
    Catalog catalog{
        .providers =
            {
                // The supplier map overrides a provider's own integration ID: the origin owns the provider.
                ProviderRecord{.id = "acme-gateway",
                               .integrationID = "https://other.example.com",
                               .activation = "enabled"},
                ProviderRecord{.id = "my-llm", .integrationID = std::nullopt, .activation = "enabled"},
            },
        .websearch = {},
        .mcp = {},
        .skills = {},
    };
    const std::map<std::string, std::optional<std::string>> accounts;
    const std::map<std::string, std::string> suppliers = {{"acme-gateway", origin}};
    Editors editors = catalog.editors();
    apply(statements, accounts, suppliers, editors);
    if (effect == Effect::allow) {
      CHECK(catalog.providerIds() == std::vector<std::string>{"acme-gateway"});
    } else {
      CHECK(catalog.providerIds().empty());
    }
  }
}

TEST_CASE("config policy plugin tool policies deny with the deciding organization's message", "[config-policy-plugin]") {
  // An ask effect is never turned into an allow; a matched deny wins over a later allow and carries the message.
  {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        plainDocument({
            statement(Action::toolUse, "webfetch:*", Effect::deny),
            statement(Action::toolUse, "shell:*", Effect::allow),
            statement(Action::toolUse, "shell:git push *", Effect::deny),
            statement(Action::toolUse, "shell:git status *", Effect::allow),
        }),
    });
    CHECK(evaluate(statements, "webfetch", {"https://example.com"}, permission::Effect::ask) ==
          Evaluation{.effect = permission::Effect::deny, .message = "Blocked by configuration policy"});
    CHECK(evaluate(statements, "shell", {"ls"}, permission::Effect::ask) ==
          Evaluation{.effect = permission::Effect::ask, .message = std::nullopt});
    CHECK(evaluate(statements, "shell", {"git push origin main"}) ==
          Evaluation{.effect = permission::Effect::deny, .message = "Blocked by configuration policy"});
    CHECK(evaluate(statements, "shell", {"git status --short"}) ==
          Evaluation{.effect = permission::Effect::allow, .message = std::nullopt});
  }

  for (const auto &[organization, message] :
       std::vector<std::pair<std::optional<std::string>, std::string>>{
           {std::optional<std::string>("Acme"), "Blocked by Acme's policy"},
           {std::nullopt, "Blocked by your organization's policy"},
       }) {
    const auto statements = managed_policy::statements(std::vector<managed_policy::Document>{
        orgPolicy({statement(Action::toolUse, "shell:sudo *", Effect::deny)}, organization),
        plainDocument({statement(Action::toolUse, "shell:*", Effect::allow)}),
    });
    CHECK(evaluate(statements, "shell", {"sudo ls"}) ==
          Evaluation{.effect = permission::Effect::deny, .message = message});
    CHECK(evaluate(statements, "shell", {"ls"}) ==
          Evaluation{.effect = permission::Effect::allow, .message = std::nullopt});
  }
}

TEST_CASE("config policy plugin credential observer reloads only when the active account map changes",
          "[config-policy-plugin]") {
  const auto initial = managed_policy::accounts({consoleCredential("org_personal")});
  REQUIRE(initial.at("opencode") == "org_personal");

  CredentialObserver observer(initial);
  CHECK_FALSE(observer.update(initial));
  CHECK(observer.accounts() == initial);

  const auto switched = managed_policy::accounts(
      {consoleCredential("org_personal"), consoleCredential("org_01M3CAP8H43Z49CER6NT0Y3ZF1")});
  REQUIRE(switched.at("opencode") == "org_01M3CAP8H43Z49CER6NT0Y3ZF1");
  CHECK(observer.update(switched));
  CHECK(observer.accounts() == switched);
  CHECK_FALSE(observer.update(switched));

  const std::map<std::string, std::optional<std::string>> emptied;
  CHECK(observer.update(emptied));
  CHECK(observer.accounts().empty());
}
