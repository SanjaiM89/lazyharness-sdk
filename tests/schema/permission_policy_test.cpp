#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/builtins_instructions.hpp"
#include "schema/managed_policy.hpp"
#include "schema/permission_policy.hpp"

using namespace lazycode::schema;
namespace pp = lazycode::schema::permission_policy;
namespace mp = lazycode::schema::managed_policy;
using config::policy::Action;
using config::policy::Effect;

namespace {

permission::Rule rule(std::string action, std::string resource, permission::Effect effect) {
  return permission::Rule{.action = std::move(action), .resource = std::move(resource), .effect = effect};
}

config::policy::Statement statement(Action action, std::string resource, Effect effect) {
  return config::policy::Statement{.action = action, .resource = std::move(resource), .effect = effect};
}

pp::Policy policyOf(permission::Ruleset rules) { return pp::fromRules({std::move(rules)}); }

bool hostFilesIgnoreCase() { return builtins_instructions::platformName() == "darwin" ||
                                    builtins_instructions::platformName() == "win32"; }

}  // namespace

TEST_CASE("ignoresCase follows path, sandbox and machine semantics") {
  const bool windows = builtins_instructions::platformName() == "win32";
  // Non-path actions ignore case only on Windows, even for Windows-looking resources.
  CHECK(pp::ignoresCase("shell", "C:/Secrets") == windows);
  CHECK(pp::ignoresCase("read", "C:/Secrets"));
  CHECK(pp::ignoresCase("edit", "//server/share/file"));
  CHECK(pp::ignoresCase("read", "\\\\server\\share\\file"));
  CHECK(pp::ignoresCase("read", "win:c:/secrets/token.txt"));
  CHECK(pp::ignoresCase("read", "local:C:/Secrets"));
  CHECK(pp::ignoresCase("external_directory", "wrk_abc123:C:/Secrets"));
  CHECK(pp::ignoresCase("read", "mac:\\\\server\\share"));

  // POSIX workspace sandboxes are case-sensitive on every host.
  CHECK_FALSE(pp::ignoresCase("read", "wrk_abc123:/src", pp::EvaluateOptions{.caseInsensitive = true}));

  // Paired machine paths use the reported OS, then options, then host default.
  CHECK_FALSE(pp::ignoresCase("read", "mac:/Users/x/.ssh/id_rsa",
                              pp::EvaluateOptions{.caseInsensitive = true,
                                                  .machineCaseInsensitive = [](const std::string &) {
                                                    return std::optional<bool>(false);
                                                  }}));
  CHECK(pp::ignoresCase("read", "mac:/Users/x/.ssh/id_rsa",
                        pp::EvaluateOptions{.caseInsensitive = true,
                                            .machineCaseInsensitive = [](const std::string &) {
                                              return std::optional<bool>();
                                            }}));
  CHECK(pp::ignoresCase("read", "mac:/Users/x/.ssh/id_rsa") == hostFilesIgnoreCase());
  CHECK_FALSE(pp::ignoresCase("read", "mac:/Users/x/.ssh/id_rsa",
                              pp::EvaluateOptions{.caseInsensitive = false}));

  // Local and unprefixed paths fall back to options then host default.
  CHECK(pp::ignoresCase("read", "local:/src/File", pp::EvaluateOptions{.caseInsensitive = true}));
  CHECK_FALSE(pp::ignoresCase("read", "src/File", pp::EvaluateOptions{.caseInsensitive = false}));
  CHECK(pp::ignoresCase("read", "src/File") == hostFilesIgnoreCase());
  // A machine-like prefix followed by a non-machine rest is not a machine path.
  CHECK(pp::ignoresCase("read", "mac:relative/path", pp::EvaluateOptions{.caseInsensitive = true}));
}

TEST_CASE("isUniversalPattern recognizes wildcard-only patterns") {
  CHECK(pp::isUniversalPattern("*"));
  CHECK(pp::isUniversalPattern("**"));
  CHECK(pp::isUniversalPattern("* *"));
  CHECK(pp::isUniversalPattern("*** *"));
  CHECK_FALSE(pp::isUniversalPattern(""));
  CHECK_FALSE(pp::isUniversalPattern("*a"));
  CHECK_FALSE(pp::isUniversalPattern("a*"));
  CHECK_FALSE(pp::isUniversalPattern("*  *"));
}

TEST_CASE("explicit actions require an allow naming them") {
  CHECK(pp::explicitAction == "artifact_publish");
  // A blanket allow (wildcard rule action) does not grant an explicit action.
  const auto wildcard = policyOf({rule("*", "*", permission::Effect::allow)});
  CHECK(pp::evaluate(wildcard, "artifact_publish", "release").effect == permission::Effect::ask);
  // An allow naming the action grants it.
  const auto named = policyOf({rule("artifact_publish", "*", permission::Effect::allow)});
  CHECK(pp::evaluate(named, "artifact_publish", "release").effect == permission::Effect::allow);
  // Denies and asks still apply however they are written.
  const auto denied = policyOf({rule("*", "*", permission::Effect::deny)});
  CHECK(pp::evaluate(denied, "artifact_publish", "release").effect == permission::Effect::deny);
  const auto asked = policyOf({rule("artifact_publish", "*", permission::Effect::ask)});
  CHECK(pp::evaluate(asked, "artifact_publish", "release").effect == permission::Effect::ask);
}

TEST_CASE("evaluate uses last-match-wins and defaults to ask") {
  const auto policy = policyOf({
      rule("shell", "*", permission::Effect::deny),
      rule("shell", "shell:git *", permission::Effect::allow),
      rule("shell", "shell:git push *", permission::Effect::deny),
  });
  // Rules match the resource; here the action's resource has no action prefix.
  const auto unprefixed = policyOf({
      rule("shell", "*", permission::Effect::deny),
      rule("shell", "git *", permission::Effect::allow),
      rule("shell", "git push *", permission::Effect::deny),
  });
  CHECK(pp::evaluate(unprefixed, "shell", "git status").effect == permission::Effect::allow);
  CHECK(pp::evaluate(unprefixed, "shell", "git push origin main").effect == permission::Effect::deny);
  CHECK(pp::evaluate(unprefixed, "shell", "ls").effect == permission::Effect::deny);
  const permission::Rule fallback = pp::evaluate(policy, "edit", "notes.md");
  CHECK(fallback.action == "edit");
  CHECK(fallback.resource == "*");
  CHECK(fallback.effect == permission::Effect::ask);
}

TEST_CASE("evaluateAll applies deny over ask over allow") {
  const auto policy = pp::overrideWith(
      pp::fromRules({}),
      {permission::Ruleset{
          rule("read", "alpha", permission::Effect::allow),
          rule("read", "beta", permission::Effect::ask),
          rule("read", "gamma", permission::Effect::deny),
      }});
  CHECK(pp::evaluateAll(policy, "read", {"alpha"}) == permission::Effect::allow);
  CHECK(pp::evaluateAll(policy, "read", {"alpha", "beta"}) == permission::Effect::ask);
  CHECK(pp::evaluateAll(policy, "read", {"alpha", "gamma"}) == permission::Effect::deny);
  CHECK(pp::evaluateAll(policy, "read", {}) == permission::Effect::allow);
}

TEST_CASE("override layers last-match-wins and fallback settles asks") {
  const auto base = policyOf({rule("read", "*.md", permission::Effect::allow)});
  const auto layers = pp::overrideWith(
      base, {permission::Ruleset{rule("read", "secret.md", permission::Effect::deny)}});
  CHECK(pp::evaluate(layers, "read", "notes.md").effect == permission::Effect::allow);
  CHECK(pp::evaluate(layers, "read", "secret.md").effect == permission::Effect::deny);

  // Empty override returns base unchanged.
  CHECK(pp::evaluate(pp::overrideWith(layers, {}), "read", "secret.md").effect == permission::Effect::deny);

  const auto asking = pp::empty();
  const auto saved = policyOf({rule("read", "*.md", permission::Effect::allow)});
  const auto settled = pp::fallback(asking, saved);
  CHECK(pp::evaluate(settled, "read", "notes.md").effect == permission::Effect::allow);
  CHECK(pp::evaluate(settled, "read", "notes.txt").effect == permission::Effect::ask);

  // fallback never overrides allow or deny from base.
  const auto allowed = policyOf({rule("read", "*.md", permission::Effect::allow)});
  const auto denied = policyOf({rule("read", "*", permission::Effect::deny)});
  CHECK(pp::evaluate(pp::fallback(allowed, denied), "read", "notes.md").effect == permission::Effect::allow);
  CHECK(pp::evaluate(pp::fallback(denied, saved), "read", "notes.md").effect == permission::Effect::deny);

  // Empty fallback is identity.
  CHECK(pp::evaluate(pp::fallback(pp::empty(), saved), "read", "notes.md").effect == permission::Effect::allow);
  CHECK(pp::evaluate(pp::fallback(saved, pp::empty()), "read", "notes.md").effect == permission::Effect::allow);
}

TEST_CASE("reachable effects, denial checks, relevant and scoped rules") {
  const auto narrow = policyOf({
      rule("shell", "*", permission::Effect::deny),
      rule("shell", "git *", permission::Effect::allow),
  });
  const std::set<permission::Effect> reachable = pp::reachableEffects(narrow, "shell");
  CHECK(reachable == std::set<permission::Effect>{permission::Effect::allow, permission::Effect::deny});
  CHECK(pp::hasDeny(narrow, "shell"));
  CHECK_FALSE(pp::isActionDenied(narrow, "shell"));

  // Narrow allow does not undo a blanket deny: both outcomes stay reachable.
  const auto blanketDeny = policyOf({rule("shell", "*", permission::Effect::deny)});
  CHECK(pp::reachableEffects(blanketDeny, "shell") == std::set<permission::Effect>{permission::Effect::deny});
  CHECK(pp::isActionDenied(blanketDeny, "shell"));
  const auto narrowAllow = pp::overrideWith(
      blanketDeny, {permission::Ruleset{rule("shell", "git status *", permission::Effect::allow)}});
  CHECK(pp::hasDeny(narrowAllow, "shell"));
  CHECK_FALSE(pp::isActionDenied(narrowAllow, "shell"));

  // A later universal rule resets the set.
  const auto reset = policyOf({
      rule("read", "a", permission::Effect::allow),
      rule("read", "*", permission::Effect::deny),
  });
  CHECK(pp::reachableEffects(reset, "read") == std::set<permission::Effect>{permission::Effect::deny});

  // Fallback unions the secondary's reachable effects into base when base can ask.
  const auto settled = pp::fallback(
      policyOf({rule("read", "a", permission::Effect::ask)}),
      policyOf({rule("read", "b", permission::Effect::allow)}));
  CHECK(pp::reachableEffects(settled, "read") ==
        std::set<permission::Effect>{permission::Effect::allow, permission::Effect::ask});
  // A universal secondary rule clears its own default ask, so ask disappears.
  const auto settledUniversal = pp::fallback(
      policyOf({rule("read", "a", permission::Effect::ask)}),
      policyOf({rule("read", "*", permission::Effect::allow)}));
  CHECK(pp::reachableEffects(settledUniversal, "read") ==
        std::set<permission::Effect>{permission::Effect::allow});
  // When base cannot ask, secondary effects are not reachable.
  const auto swallowed = pp::fallback(
      policyOf({rule("read", "*", permission::Effect::deny)}),
      policyOf({rule("read", "*", permission::Effect::allow)}));
  CHECK(pp::reachableEffects(swallowed, "read") == std::set<permission::Effect>{permission::Effect::deny});

  // relevant lists matching rules for diagnostics, secondary before base for fallback.
  const auto fallbackRules = pp::fallback(
      policyOf({rule("read", "a", permission::Effect::ask)}),
      policyOf({rule("read", "b", permission::Effect::deny)}));
  const auto relevant = pp::relevant(fallbackRules, "read");
  REQUIRE(relevant.size() == 2);
  CHECK(relevant[0].resource == "b");
  CHECK(relevant[1].resource == "a");

  // scopedRules keeps live non-universal rules and drops superseded ones.
  const auto scoped = policyOf({
      rule("shell", "git *", permission::Effect::deny),
      rule("shell", "*", permission::Effect::allow),
      rule("shell", "rm -rf *", permission::Effect::deny),
  });
  const auto live = pp::scopedRules(scoped, "shell");
  REQUIRE(live.size() == 1);
  CHECK(live[0].resource == "rm -rf *");
  const auto fallbackScoped = pp::fallback(
      policyOf({rule("shell", "a", permission::Effect::deny)}), scoped);
  const auto combined = pp::scopedRules(fallbackScoped, "shell");
  REQUIRE(combined.size() == 2);
}

TEST_CASE("managed policy statements keep earliest-loaded first with messages") {
  const auto info = config::Info{.policies = std::vector<config::policy::Info>{
                                     statement(Action::toolUse, "shell:*", Effect::deny)}};
  const auto other = config::Info{.policies = std::vector<config::policy::Info>{
                                      statement(Action::toolUse, "shell:git *", Effect::allow)}};

  const std::vector<config::Entry> entries{
      config::Document{.info = info},
      config::Directory{.path = "/ignored"},
      config::Document{.info = other},
  };
  const auto statements = mp::statements(entries);
  REQUIRE(statements.size() == 2);
  // Later entries reverse so earliest-loaded policy wins last-match-wins.
  CHECK(statements[0].resource == "shell:git *");
  CHECK(statements[1].resource == "shell:*");
  CHECK(statements[0].message == "Blocked by configuration policy");

  const std::vector<mp::Document> orgEntries{
      mp::Document{.document = config::Document{.info = info}, .integration = true, .organization = "Acme"},
      mp::Document{.document = config::Document{.info = other}, .integration = false},
  };
  const auto orgStatements = mp::statements(orgEntries);
  REQUIRE(orgStatements.size() == 2);
  CHECK(orgStatements[0].message == "Blocked by configuration policy");
  CHECK(orgStatements[1].message == "Blocked by Acme's policy");

  const std::vector<mp::Document> anonymousOrg{
      mp::Document{.document = config::Document{.info = info}, .integration = true, .organization = std::nullopt},
      mp::Document{.document = config::Document{.info = info}, .integration = true, .organization = ""},
  };
  for (const auto &item : mp::statements(anonymousOrg)) {
    CHECK(item.message == "Blocked by your organization's policy");
  }
}

TEST_CASE("managed policy tool decisions mirror upstream policy cases") {
  const auto document = [](std::vector<config::policy::Info> policies) {
    return mp::Document{.document = config::Document{.info = config::Info{.policies = std::move(policies)}}};
  };
  const auto evaluate = [](const std::vector<mp::Document> &entries, const std::string &action,
                           const std::vector<std::string> &resources, permission::Effect fallback = permission::Effect::allow,
                           const pp::EvaluateOptions &options = {}) {
    const auto statements = mp::statements(entries);
    const auto match = mp::toolPolicy(statements, mp::ToolRequest{.action = action, .resources = resources}, options);
    if (match && match->effect == permission::Effect::deny)
      return std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::deny, match->message};
    return std::pair<permission::Effect, std::optional<std::string>>{fallback, std::nullopt};
  };

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "shell:*", Effect::deny),
        statement(Action::toolUse, "shell:git *", Effect::allow),
        statement(Action::toolUse, "shell:git push *", Effect::deny),
    })};
    CHECK(evaluate(entries, "shell", {"git status"}, permission::Effect::ask).first == permission::Effect::ask);
    CHECK(evaluate(entries, "shell", {"git push origin main"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "shell", {"ls"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "edit", {"notes.md"}).first == permission::Effect::allow);
  }

  {
    const std::vector<mp::Document> entries{mp::Document{
        .document = config::Document{.info = config::Info{.policies = std::vector<config::policy::Info>{
                                        statement(Action::toolUse, "read:*.env", Effect::deny),
                                        statement(Action::toolUse, "shell:git push*", Effect::deny)}}},
        .integration = true,
        .organization = "Acme",
    }};
    const permission::Effect files = hostFilesIgnoreCase() ? permission::Effect::deny : permission::Effect::allow;
    CHECK(evaluate(entries, "read", {"secrets.ENV"}).first == files);
    const permission::Effect commands = builtins_instructions::platformName() == "win32" ? permission::Effect::deny : permission::Effect::allow;
    CHECK(evaluate(entries, "shell", {"GIT PUSH origin dev"}).first == commands);
  }

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "read:win:C:/Secrets/*", Effect::deny),
    })};
    CHECK(evaluate(entries, "read", {"win:c:/secrets/token.txt"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "read", {"win:C:/Public/readme.md"}).first == permission::Effect::allow);
  }

  {
    const std::vector<mp::Document> linuxEntries{document({
        statement(Action::toolUse, "read:src/*", Effect::deny),
        statement(Action::toolUse, "read:src/public/*", Effect::allow),
        statement(Action::toolUse, "read:docs:v2/*", Effect::deny),
        statement(Action::toolUse, "read:docs:v2/public/*", Effect::allow),
    })};
    const pp::EvaluateOptions linuxOptions{.caseInsensitive = false};
    CHECK(evaluate(linuxEntries, "read", {"src/public/readme.md"}, permission::Effect::allow, linuxOptions).first == permission::Effect::allow);
    CHECK(evaluate(linuxEntries, "read", {"src/PUBLIC/secret.md"}, permission::Effect::allow, linuxOptions).first == permission::Effect::deny);
    CHECK(evaluate(linuxEntries, "read", {"docs:v2/PUBLIC/secret.ts"}, permission::Effect::allow, linuxOptions).first == permission::Effect::deny);

    const std::vector<mp::Document> winEntries{document({
        statement(Action::toolUse, "read:src/secret.ts", Effect::deny),
    })};
    const pp::EvaluateOptions winOptions{.caseInsensitive = true};
    CHECK(evaluate(winEntries, "read", {"src/SECRET.ts"}, permission::Effect::allow, winOptions).first == permission::Effect::deny);
  }

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "read:mac:/Users/x/.ssh/*", Effect::deny),
        statement(Action::toolUse, "read:box:/work/src/*", Effect::deny),
        statement(Action::toolUse, "read:box:/work/src/public/*", Effect::allow),
    })};
    const pp::EvaluateOptions options{.machineCaseInsensitive = [](const std::string &machine) -> std::optional<bool> {
      if (machine == "mac") return true;
      if (machine == "box") return false;
      return std::nullopt;
    }};
    CHECK(evaluate(entries, "read", {"mac:/Users/x/.SSH/id_rsa"}, permission::Effect::allow, options).first == permission::Effect::deny);
    CHECK(evaluate(entries, "read", {"box:/work/src/public/readme.md"}, permission::Effect::allow, options).first == permission::Effect::allow);
    CHECK(evaluate(entries, "read", {"box:/work/src/PUBLIC/secret.md"}, permission::Effect::allow, options).first == permission::Effect::deny);
  }

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "shell:git push *", Effect::deny),
    })};
    CHECK(evaluate(entries, "shell", {"git push"}) ==
          std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::deny, "Blocked by configuration policy"});
    CHECK(evaluate(entries, "shell", {"git push origin main"}) ==
          std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::deny, "Blocked by configuration policy"});
    CHECK(evaluate(entries, "shell", {"git status", "git push"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "shell", {"git status"}) ==
          std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::allow, std::nullopt});
    CHECK(evaluate(entries, "edit", {"git push"}) ==
          std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::allow, std::nullopt});
  }

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "webfetch:*", Effect::deny),
        statement(Action::toolUse, "shell:*", Effect::allow),
    })};
    CHECK(evaluate(entries, "webfetch", {"https://example.com"}, permission::Effect::ask).first == permission::Effect::deny);
    CHECK(evaluate(entries, "shell", {"ls"}, permission::Effect::ask).first == permission::Effect::ask);
  }

  {
    const std::vector<mp::Document> entries{document({
        statement(Action::toolUse, "shell:*", Effect::deny),
        statement(Action::toolUse, "shell:git status *", Effect::allow),
    })};
    CHECK(evaluate(entries, "shell", {"git status --short"}).first == permission::Effect::allow);
    CHECK(evaluate(entries, "shell", {"rm -rf /"}).first == permission::Effect::deny);
  }

  {
    const std::vector<mp::Document> entries{document({statement(Action::toolUse, "*", Effect::deny)})};
    CHECK(evaluate(entries, "question", {"*"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "read", {"/tmp/notes.txt"}).first == permission::Effect::deny);
    CHECK(evaluate(entries, "github_delete_repository", {"*"}).first == permission::Effect::deny);
  }

  for (const auto &input : std::vector<std::pair<std::optional<std::string>, std::string>>{
           {"Acme", "Blocked by Acme's policy"},
           {std::nullopt, "Blocked by your organization's policy"},
       }) {
    const std::vector<mp::Document> entries{
        mp::Document{.document = config::Document{.info = config::Info{.policies = std::vector<config::policy::Info>{
                                          statement(Action::toolUse, "shell:sudo *", Effect::deny)}}},
                     .integration = true,
                     .organization = input.first},
        document({statement(Action::toolUse, "shell:*", Effect::allow)}),
    };
    CHECK(evaluate(entries, "shell", {"sudo ls"}) ==
          std::pair<permission::Effect, std::optional<std::string>>{permission::Effect::deny, input.second});
    CHECK(evaluate(entries, "shell", {"ls"}).first == permission::Effect::allow);
  }
}

TEST_CASE("managed policy auto deny and opaque shell decisions") {
  const auto makeStatements = [](std::vector<config::policy::Info> policies) {
    return mp::statements({mp::Document{.document = config::Document{.info = config::Info{.policies = std::move(policies)}}}});
  };
  const mp::ToolRequest shellRequest{.action = "shell", .resources = {"ls"}};

  {
    const auto statements = makeStatements({statement(Action::experimentalToolAuto, "shell:*", Effect::deny)});
    const auto match = mp::toolPolicy(statements, shellRequest);
    REQUIRE(match);
    CHECK(match->effect == permission::Effect::ask);
    CHECK_FALSE(match->message.has_value());
  }
  {
    const auto statements = makeStatements({
        statement(Action::experimentalToolAuto, "shell:*", Effect::deny),
        statement(Action::toolUse, "shell:*", Effect::deny),
    });
    const auto match = mp::toolPolicy(statements, shellRequest);
    REQUIRE(match);
    CHECK(match->effect == permission::Effect::deny);
    CHECK(match->message == "Blocked by configuration policy");
  }
  {
    // An unanalyzable shell command has no parsed resources; it requires
    // approval when shell use is denied.
    const auto statements = makeStatements({statement(Action::toolUse, "shell:*", Effect::deny)});
    mp::ToolRequest opaque{.action = "shell",
                           .resources = {},
                           .metadata = std::map<std::string, Json>{{"reason", "dynamic-execution"}}};
    const auto match = mp::toolPolicy(statements, opaque);
    REQUIRE(match);
    CHECK(match->effect == permission::Effect::ask);

    // A later broad allow lifts the earlier shell deny.
    const auto lifted = makeStatements({
        statement(Action::toolUse, "shell:*", Effect::deny),
        statement(Action::toolUse, "shell:*", Effect::allow),
    });
    CHECK_FALSE(mp::toolPolicy(lifted, opaque).has_value());
    // A scoped allow does not lift the deny for opaque commands.
    const auto scoped = makeStatements({
        statement(Action::toolUse, "shell:*", Effect::deny),
        statement(Action::toolUse, "shell:git status *", Effect::allow),
    });
    const auto scopedMatch = mp::toolPolicy(scoped, opaque);
    REQUIRE(scopedMatch);
    CHECK(scopedMatch->effect == permission::Effect::ask);
  }
  {
    // A non-string reason is not an opaque shell metadata marker.
    const auto statements = makeStatements({statement(Action::toolUse, "shell:*", Effect::deny)});
    mp::ToolRequest request{.action = "shell",
                            .resources = {},
                            .metadata = std::map<std::string, Json>{{"reason", 1}}};
    CHECK_FALSE(mp::toolPolicy(statements, request).has_value());
  }
}

TEST_CASE("managed policy save decisions check resources and save entries") {
  const auto statements = mp::statements({mp::Document{.document = config::Document{.info = config::Info{
      .policies = std::vector<config::policy::Info>{
          statement(Action::experimentalPermissionSave, "shell:git push *", Effect::deny),
          statement(Action::experimentalPermissionSave, "edit:secrets/*", Effect::deny),
      }}}}});
  CHECK(mp::saveDenied(statements, mp::ToolRequest{.action = "shell", .resources = {"git push"}}));
  CHECK(mp::saveDenied(statements, mp::ToolRequest{.action = "shell", .resources = {"git status"},
                                                   .save = std::vector<std::string>{"git push"}}));
  CHECK_FALSE(mp::saveDenied(statements, mp::ToolRequest{.action = "shell", .resources = {"git status"}}));
  CHECK(mp::saveDenied(statements, mp::ToolRequest{.action = "edit", .resources = {"secrets/key"}}));
  CHECK_FALSE(mp::saveDenied(statements, mp::ToolRequest{.action = "edit", .resources = {"notes.md"}}));
}

TEST_CASE("managed policy integration resources and credential accounts") {
  CHECK(mp::integrationResource("opencode") == "opencode");
  CHECK(mp::integrationResource("opencode", std::nullopt) == "opencode");
  CHECK(mp::integrationResource("opencode", "") == "opencode");
  CHECK(mp::integrationResource("https://ai.acme.com", "org_1") == "https://ai.acme.com#org_1");

  const auto oauth = [](std::optional<credential::Metadata> metadata) {
    return credential::Value{credential::OAuth{
        .methodID = "device", .refresh = "r", .access = "a", .expires = 1, .metadata = std::move(metadata)}};
  };
  using credential::Metadata;
  CHECK(mp::account(oauth(Metadata{{"orgID", "org_a"}, {"accountID", "acc_p"}})) == "org_a");
  CHECK(mp::account(oauth(Metadata{{"accountID", "acc_p"}})) == "acc_p");
  CHECK(mp::account(oauth(Metadata{{"orgID", ""}, {"accountID", "acc_p"}})) == "acc_p");
  CHECK_FALSE(mp::account(oauth(Metadata{{"orgID", 1}, {"accountID", ""}})).has_value());
  CHECK_FALSE(mp::account(oauth(std::nullopt)).has_value());
  const credential::Value key = credential::Key{.key = "k", .metadata = Metadata{{"orgID", "org_k"}}};
  CHECK(mp::account(key) == "org_k");

  const std::vector<credential::Entry> entries{
      credential::Entry{.id = "c1", .integrationID = "opencode", .value = oauth(Metadata{{"orgID", "org_old"}})},
      credential::Entry{.id = "c2", .integrationID = "anthropic", .value = key},
      credential::Entry{.id = "c3", .integrationID = "opencode", .value = oauth(Metadata{{"accountID", "acc_new"}})},
  };
  const auto mapped = mp::accounts(entries);
  REQUIRE(mapped.size() == 2);
  // Credentials list each integration's active credential last.
  CHECK(mapped.at("opencode") == "acc_new");
  CHECK(mapped.at("anthropic") == "org_k");
}

TEST_CASE("managed policy integration decisions keep accounts out of bare-ID allows") {
  const auto statements = mp::statements({mp::Document{.document = config::Document{.info = config::Info{
      .policies = std::vector<config::policy::Info>{
          statement(Action::integrationUse, "*", Effect::deny),
          statement(Action::integrationUse, "anthropic", Effect::allow),
          statement(Action::integrationUse, "opencode", Effect::allow),
      }}}}});
  CHECK(mp::decision(statements, Action::integrationUse, "anthropic") == Effect::allow);
  CHECK(mp::decision(statements, Action::integrationUse, mp::integrationResource("opencode")) == Effect::allow);
  CHECK(mp::decision(statements, Action::integrationUse, mp::integrationResource("opencode", "org_other")) ==
        Effect::deny);
  CHECK(mp::decision(statements, Action::providerUse, "opencode") == Effect::allow);
}
