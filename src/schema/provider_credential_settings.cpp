#include "schema/provider_credential_settings.hpp"

#include <utility>

namespace lazycode::schema::provider_credential_settings {

std::map<std::string, std::string> metadataSettings(const std::optional<credential::Metadata> &metadata,
                                                    const std::vector<std::string> &keys) {
  std::map<std::string, std::string> out;
  if (!metadata) return out;
  for (const std::string &key : keys) {
    const auto found = metadata->find(key);
    if (found == metadata->end() || !found->second.is_string()) continue;
    std::string value = found->second.get<std::string>();
    if (value.empty()) continue;
    out.insert_or_assign(key, std::move(value));
  }
  return out;
}

}  // namespace lazycode::schema::provider_credential_settings
