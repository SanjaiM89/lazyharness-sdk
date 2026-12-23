#include <catch2/catch_test_macros.hpp>

#include "schema/session_asset.hpp"

using namespace lazycode::schema;
namespace asset = lazycode::schema::session_asset;

TEST_CASE("SessionAsset.Info round-trips minimal and full shapes", "[session-asset]") {
  const Json minimal = {{"id", "msg_1:file:0"},
                        {"sessionID", "ses_test"},
                        {"messageID", "msg_1"},
                        {"source", "user"},
                        {"type", "image"},
                        {"mime", "image/png"},
                        {"key", "file:local:/tmp/a.png"},
                        {"time", {{"created", 1}, {"updated", 2}}}};
  const auto decoded = decode<asset::Info>(minimal);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == minimal);

  Json full = minimal;
  full["callID"] = "call_1";
  full["name"] = "a.png";
  full["blobID"] = "blob_0123456789ababcdefghijklmn";
  full["path"] = "/tmp/a.png";
  full["environmentID"] = "local";
  full["bytes"] = 42;
  full["size"] = {{"width", 10}, {"height", 20}};
  full["durationMs"] = 5;
  full["text"] = "look at a.png";
  const auto decodedFull = decode<asset::Info>(full);
  REQUIRE(decodedFull.hasValue());
  REQUIRE(encode(decodedFull.value()) == full);
}

TEST_CASE("SessionAsset.Info rejects malformed identifiers and literals", "[session-asset]") {
  Json value = {{"id", "x"},
                {"sessionID", "ses_test"},
                {"messageID", "msg_1"},
                {"source", "user"},
                {"type", "image"},
                {"mime", "image/png"},
                {"key", "k"},
                {"time", {{"created", 1}, {"updated", 2}}}};
  Json bad = value;
  bad["sessionID"] = "nope";
  REQUIRE_FALSE(decode<asset::Info>(bad).hasValue());
  bad = value;
  bad["messageID"] = "nope";
  REQUIRE_FALSE(decode<asset::Info>(bad).hasValue());
  bad = value;
  bad["blobID"] = "blob_short";
  REQUIRE_FALSE(decode<asset::Info>(bad).hasValue());
  bad = value;
  bad["type"] = "hologram";
  REQUIRE_FALSE(decode<asset::Info>(bad).hasValue());
  bad = value;
  bad["source"] = "aliens";
  REQUIRE_FALSE(decode<asset::Info>(bad).hasValue());
}

TEST_CASE("SessionAsset counts, order and list cursor validation", "[session-asset]") {
  const Json counts = {{"image", 1}, {"video", 2}, {"audio", 3}, {"document", 4}};
  const auto decoded = decode<asset::Counts>(counts);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == counts);

  REQUIRE(decode<asset::Order>(Json("asc")).value() == asset::Order::asc);
  REQUIRE_FALSE(decode<asset::Order>(Json("up")).hasValue());

  REQUIRE(asset::isValidListCursor("12.34"));
  REQUIRE_FALSE(asset::isValidListCursor("12"));
  REQUIRE_FALSE(asset::isValidListCursor(".34"));
  REQUIRE_FALSE(asset::isValidListCursor("12."));
  REQUIRE_FALSE(asset::isValidListCursor("1.2.3"));
  REQUIRE_FALSE(asset::isValidListCursor("1a.2"));
}

TEST_CASE("SessionAsset events decode their data", "[session-asset]") {
  REQUIRE(asset::events::Definitions().size() == 3);
  const Json added = {{"sessionID", "ses_test"},
                      {"asset",
                       {{"id", "msg_1:file:0"},
                        {"sessionID", "ses_test"},
                        {"messageID", "msg_1"},
                        {"source", "tool"},
                        {"type", "document"},
                        {"mime", "application/pdf"},
                        {"key", "sha256:abc"},
                        {"time", {{"created", 1}, {"updated", 1}}}}}};
  const auto decoded = asset::events::Added().decodeData(added);
  REQUIRE(decoded.hasValue());
  REQUIRE(asset::events::Added().encodeData(decoded.value()) == added);

  const Json removed = {{"sessionID", "ses_test"}, {"assetID", "msg_1:file:0"}};
  const auto decodedRemoved = asset::events::Removed().decodeData(removed);
  REQUIRE(decodedRemoved.hasValue());
  REQUIRE(asset::events::Removed().encodeData(decodedRemoved.value()) == removed);
  REQUIRE_FALSE(asset::events::Removed().decodeData(Json{{"sessionID", "ses_test"}}).hasValue());
}
