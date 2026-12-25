#include <catch2/catch_test_macros.hpp>

#include "schema/connection.hpp"

using namespace lazycode::schema;

TEST_CASE("Connection key identifies credentials and environment entries by source only", "[connection]") {
  namespace conn = connection;
  const conn::CredentialInfo credential{"cred_abc", "Work account", conn::Method::oauth,
                                        conn::Status{"needs_auth", "expired", std::nullopt},
                                        conn::Experimental{"identity"}};
  const conn::EnvInfo env{"OPENAI_API_KEY", std::nullopt};
  REQUIRE(conn::key(credential) == std::optional<std::string>("credential:cred_abc"));
  REQUIRE(conn::key(env) == std::optional<std::string>("env:OPENAI_API_KEY"));
  REQUIRE(conn::key(conn::Info{credential}) == std::optional<std::string>("credential:cred_abc"));
  REQUIRE(conn::key(conn::Info{env}) == std::optional<std::string>("env:OPENAI_API_KEY"));
  REQUIRE_FALSE(conn::key(std::optional<conn::Info>{}).has_value());
  REQUIRE(conn::key(std::optional<conn::Info>{conn::Info{credential}}) ==
          std::optional<std::string>("credential:cred_abc"));
}
