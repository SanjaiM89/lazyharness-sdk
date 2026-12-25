#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/connection.hpp"
#include "schema/provider_modal.hpp"
#include "util/shared_cache.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::provider_modal;

TEST_CASE("Modal models key includes connection access, secret fingerprint and trimmed base URL", "[provider-modal]") {
  connection::CredentialInfo credential;
  credential.id = "cred-1";
  credential.label = "Modal key";
  credential.method = connection::Method::key;
  const std::optional<connection::Info> connected = connection::Info{credential};

  const std::string fingerprint = lazycode::util::shared_cache::fingerprint("secret-token");
  CHECK(modelsKey(connected, "secret-token", "https://modal.example/v1///") ==
        "modal:credential:cred-1:" + fingerprint + ":https://modal.example/v1");
  CHECK(modelsKey(std::nullopt, "secret-token", "https://modal.example/v1") ==
        "modal:env:MODAL_PROXY_TOKEN:" + fingerprint + ":https://modal.example/v1");

  connection::EnvInfo env;
  env.name = "CUSTOM_MODAL_TOKEN";
  CHECK(modelsKey(connection::Info{env}, "", "http://localhost:1234/") ==
        "modal:env:CUSTOM_MODAL_TOKEN:" + lazycode::util::shared_cache::fingerprint("") + ":http://localhost:1234");
  CHECK(modelsKey(std::nullopt, "secret-token", "///") ==
        "modal:env:MODAL_PROXY_TOKEN:" + fingerprint + ":");
}
