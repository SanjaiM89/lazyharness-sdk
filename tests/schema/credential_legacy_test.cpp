#include <catch2/catch_test_macros.hpp>

#include "schema/credential_legacy.hpp"

using namespace lazycode::schema;

TEST_CASE("decodes key form answers written to configuration before v2.1 into metadata, keeping answers first",
          "[credential-legacy]") {
  const Json legacy = {{"type", "key"},
                       {"key", "secret"},
                       {"metadata", {{"imported", true}, {"resourceName", "older"}}},
                       {"configuration", {{"resourceName", "answered"}, {"accountId", "account"}}}};
  const auto decoded = credential_legacy::decodeValue(legacy);
  REQUIRE(decoded.hasValue());
  const credential::Key expected{"secret", credential::Metadata{{"imported", true}, {"resourceName", "answered"}, {"accountId", "account"}}};
  REQUIRE(std::get<credential::Key>(decoded.value()) == expected);
  REQUIRE(encode(decoded.value()) == Json({{"type", "key"},
                                            {"key", "secret"},
                                            {"metadata", {{"imported", true}, {"resourceName", "answered"}, {"accountId", "account"}}}}));

  const Json legacyNoMetadata = {{"type", "key"}, {"key", "secret"}, {"configuration", {{"resourceName", "answered"}}}};
  const auto decodedSecond = credential_legacy::decodeValue(legacyNoMetadata);
  REQUIRE(decodedSecond.hasValue());
  REQUIRE(std::get<credential::Key>(decodedSecond.value()).metadata ==
          std::optional<credential::Metadata>(credential::Metadata{{"resourceName", "answered"}}));
}

TEST_CASE("decodes current values and exported entries unchanged", "[credential-legacy]") {
  const Json current = {{"type", "key"}, {"key", "secret"}, {"metadata", {{"resourceName", "answered"}}}};
  const auto decoded = credential_legacy::decodeValue(current);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == current);

  const Json external = {{"type", "external"}, {"methodID", "azure-cli"}, {"metadata", {{"resourceName", "answered"}}}};
  const auto decodedExternal = credential_legacy::decodeValue(external);
  REQUIRE(decodedExternal.hasValue());
  REQUIRE(encode(decodedExternal.value()) == external);

  const Json entry = {{"id", "cred_legacy"},
                      {"integrationID", "azure"},
                      {"label", "Work"},
                      {"active", true},
                      {"value",
                       {{"type", "key"},
                        {"key", "secret"},
                        {"metadata", {{"imported", true}, {"resourceName", "older"}}},
                        {"configuration", {{"resourceName", "answered"}, {"accountId", "account"}}}}}};
  const auto decodedEntry = credential_legacy::decodeEntry(entry);
  REQUIRE(decodedEntry.hasValue());
  REQUIRE(decodedEntry.value().id == "cred_legacy");
  REQUIRE(std::get<credential::Key>(decodedEntry.value().value).metadata ==
          std::optional<credential::Metadata>(
              credential::Metadata{{"imported", true}, {"resourceName", "answered"}, {"accountId", "account"}}));
}

TEST_CASE("rejects invalid legacy configuration", "[credential-legacy]") {
  const Json bad = {{"type", "key"}, {"key", "secret"}, {"configuration", "answered"}};
  REQUIRE_FALSE(credential_legacy::decodeValue(bad).hasValue());
}

TEST_CASE("the public credential schema does not know configuration", "[credential-legacy]") {
  const Json legacy = {{"type", "key"},
                       {"key", "secret"},
                       {"metadata", {{"imported", true}, {"resourceName", "older"}}},
                       {"configuration", {{"resourceName", "answered"}, {"accountId", "account"}}}};
  const auto decoded = decode<credential::Value>(legacy);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == Json({{"type", "key"},
                                            {"key", "secret"},
                                            {"metadata", {{"imported", true}, {"resourceName", "older"}}}}));
}
