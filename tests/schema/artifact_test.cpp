#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/artifact.hpp"

using namespace lazycode::schema;

TEST_CASE("Artifact.ID is art_ prefixed", "[artifact]") {
  REQUIRE(artifact::isValidID(artifact::createID()));
  REQUIRE(artifact::isValidID("art_abc"));
  REQUIRE_FALSE(artifact::isValidID("artifact_abc"));
}

TEST_CASE("Artifact.ProviderID trims and rejects empty ids", "[artifact]") {
  REQUIRE(artifact::decodeProviderID("  cloudflare \n") == "cloudflare");
  REQUIRE_FALSE(artifact::decodeProviderID("   ").has_value());
}

TEST_CASE("Artifact.Manifest round-trips bindings and crons", "[artifact]") {
  const artifact::Manifest manifest{
      .assets = "public",
      .spa = true,
      .bindings = {artifact::Binding{.name = "db", .kind = artifact::BindingKind::sqlite, .migrations = std::vector<std::string>{"migrations"}}},
      .crons = {artifact::Cron{.schedule = "0 * * * *", .path = "/tick"}},
  };
  const Json encoded = encode(manifest);
  const auto decoded = decode<artifact::Manifest>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == manifest);
  REQUIRE_FALSE(encoded.contains("server"));
}

TEST_CASE("Artifact.Info validates ids and session ids", "[artifact]") {
  const artifact::Info info{
      .id = "art_01abc",
      .provider = "cloudflare",
      .sessionID = "ses_01abc",
      .title = "Example",
      .entry = "index.html",
      .url = "https://example.test",
      .visibility = artifact::Visibility::public_,
      .time = {.created = 1, .updated = 2},
  };
  const Json encoded = encode(info);
  REQUIRE(encoded.at("visibility") == "public");
  REQUIRE(decode<artifact::Info>(encoded).value() == info);

  Json bad = encoded;
  bad["id"] = "nope";
  REQUIRE_FALSE(decode<artifact::Info>(bad).hasValue());
  bad = encoded;
  bad["sessionID"] = "nope";
  REQUIRE_FALSE(decode<artifact::Info>(bad).hasValue());
}
