#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/provider_credential_settings.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::provider_credential_settings;

TEST_CASE("ProviderCredentialSettings picks listed non-empty string metadata", "[provider-credential-settings]") {
  const credential::Metadata metadata = {
      {"accountId", "acct-1"}, {"gatewayId", "gw-2"}, {"profile", "work"},
      {"empty", ""},           {"count", 3},         {"enabled", true},
      {"nothing", nullptr},     {"nested", Json{{"a", 1}}}, {"list", Json::array({1, 2})},
  };

  CHECK(metadataSettings(metadata, {"accountId", "gatewayId"}) ==
        std::map<std::string, std::string>{{"accountId", "acct-1"}, {"gatewayId", "gw-2"}});

  CHECK(metadataSettings(metadata, {"profile", "empty", "count", "enabled", "nothing", "nested", "list"}) ==
        std::map<std::string, std::string>{{"profile", "work"}});

  CHECK(metadataSettings(metadata, {"missing"}) == std::map<std::string, std::string>{});
  CHECK(metadataSettings(metadata, {}).empty());
  CHECK(metadataSettings(std::nullopt, {"profile", "accountId"}).empty());
}
