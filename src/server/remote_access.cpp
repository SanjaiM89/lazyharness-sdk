#include "server/remote_access.hpp"

namespace lazycode::server::remote_access {

namespace {

template <class Policy>
std::optional<std::string> deniedFrom(const std::vector<Policy> &policies) {
  const Policy *policy = schema::managed_policy::match(
      policies, schema::config::policy::Action::experimentalServerPair, "*");
  if (policy == nullptr || policy->effect != schema::config::policy::Effect::deny) return std::nullopt;
  return schema::managed_policy::messageOf(*policy).value_or("") + ": remote access is turned off";
}

}  // namespace

bool remotePeer(const std::optional<std::string> &address) {
  if (!address) return false;
  const std::string &value = *address;
  if (value.starts_with("127.") || value.starts_with("::ffff:127.")) return false;
  if (value == "::1") return false;
  return true;
}

std::optional<std::string> deniedMessage(const std::vector<schema::config::Entry> &entries) {
  return deniedFrom(schema::managed_policy::statements(entries));
}

std::optional<std::string> deniedMessage(const std::vector<schema::managed_policy::Document> &entries) {
  return deniedFrom(schema::managed_policy::statements(entries));
}

}  // namespace lazycode::server::remote_access
