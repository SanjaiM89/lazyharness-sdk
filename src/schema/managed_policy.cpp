#include "schema/managed_policy.hpp"

#include <utility>

namespace lazycode::schema::managed_policy {

namespace {

std::string blocked(const std::optional<std::string> &organization) {
  if (organization && !organization->empty()) return "Blocked by " + *organization + "'s policy";
  return "Blocked by your organization's policy";
}

void appendStatements(std::vector<Statement> &out, const config::Document &document, bool integration,
                      const std::optional<std::string> &organization) {
  if (!document.info.policies) return;
  const std::string message = integration ? blocked(organization) : "Blocked by configuration policy";
  for (const auto &policy : *document.info.policies) {
    out.push_back(Statement{
        .action = policy.action,
        .resource = policy.resource,
        .effect = policy.effect,
        .message = message,
    });
  }
}

const std::optional<credential::Metadata> &metadataOf(const credential::Value &value) {
  return std::visit(
      [](const auto &item) -> const std::optional<credential::Metadata> & { return item.metadata; }, value);
}

std::optional<std::string> metadataString(const credential::Metadata &metadata, const std::string &key) {
  const auto found = metadata.find(key);
  if (found == metadata.end() || !found->second.is_string()) return std::nullopt;
  const std::string text = found->second.get<std::string>();
  if (text.empty()) return std::nullopt;
  return text;
}

}  // namespace

std::vector<Statement> statements(const std::vector<Document> &entries) {
  std::vector<Statement> out;
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    appendStatements(out, it->document, it->integration, it->organization);
  }
  return out;
}

std::vector<Statement> statements(const std::vector<config::Entry> &entries) {
  std::vector<Statement> out;
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    if (const auto *document = std::get_if<config::Document>(&*it)) {
      appendStatements(out, *document, false, std::nullopt);
    }
  }
  return out;
}

std::string integrationResource(const std::string &integrationID, const std::optional<std::string> &account) {
  if (account && !account->empty()) return integrationID + "#" + *account;
  return integrationID;
}

std::optional<std::string> account(const credential::Value &value) {
  const auto &metadata = metadataOf(value);
  if (!metadata) return std::nullopt;
  if (const auto org = metadataString(*metadata, "orgID")) return org;
  if (const auto accountID = metadataString(*metadata, "accountID")) return accountID;
  return std::nullopt;
}

std::map<std::string, std::optional<std::string>> accounts(const std::vector<credential::Entry> &credentials) {
  // Credentials list each integration's active credential last.
  std::map<std::string, std::optional<std::string>> out;
  for (const auto &entry : credentials) {
    out[entry.integrationID] = account(entry.value);
  }
  return out;
}

}  // namespace lazycode::schema::managed_policy
