#include "schema/provider_modal.hpp"

#include "util/shared_cache.hpp"

namespace lazycode::schema::provider_modal {

std::string modelsKey(const std::optional<connection::Info> &connection, std::string_view apiKey,
                      std::string_view baseURL) {
  const std::string access = connection::key(connection).value_or(std::string(envAccess));
  while (!baseURL.empty() && baseURL.back() == '/') baseURL.remove_suffix(1);
  return "modal:" + access + ":" + util::shared_cache::fingerprint(apiKey) + ":" + std::string(baseURL);
}

}  // namespace lazycode::schema::provider_modal
