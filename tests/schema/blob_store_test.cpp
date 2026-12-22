#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/blob_store.hpp"

using namespace lazycode::schema;

TEST_CASE("Blob.ID validates the strict stored shape", "[blob-store]") {
  const std::string id = blob_store::createID();
  REQUIRE(blob_store::isValidID(id));
  REQUIRE(blob_store::isValidID("blob_0123456789abABCDEFGHIJKLMN"));
  REQUIRE_FALSE(blob_store::isValidID("blob_0123456789ABabcdefghijklmn"));
  REQUIRE_FALSE(blob_store::isValidID("blob_0123456789abshort"));
  REQUIRE_FALSE(blob_store::isValidID("blob_0123456789abABCDEFGHIJKLM-"));
}

TEST_CASE("Blob.ListCursor round-trips the filter and anchor", "[blob-store]") {
  const blob_store::ListAnchor anchor{
      .sessionID = "ses_01abc",
      .mime = "image/png",
      .time = 1234.5,
      .id = "blob_0123456789abABCDEFGHIJKLMN",
      .direction = blob_store::Direction::previous,
  };
  const auto cursor = blob_store::makeListCursor(anchor);
  const auto parsed = blob_store::parseListCursor(cursor);
  REQUIRE(parsed.hasValue());
  REQUIRE(parsed.value() == anchor);

  const blob_store::ListAnchor bare{.time = 1, .id = "blob_0123456789abABCDEFGHIJKLMN"};
  const auto bareParsed = blob_store::parseListCursor(blob_store::makeListCursor(bare));
  REQUIRE(bareParsed.hasValue());
  REQUIRE(bareParsed.value() == bare);
}

TEST_CASE("Blob.ListCursor rejects invalid cursors", "[blob-store]") {
  REQUIRE_FALSE(blob_store::parseListCursor("not base64!").hasValue());
  REQUIRE_FALSE(blob_store::parseListCursor("e30").hasValue());  // "{}"
}

TEST_CASE("Blob.Info keeps only the fields its type defines", "[blob-store]") {
  const Json image = {
      {"type", "image"},
      {"id", "blob_0123456789abABCDEFGHIJKLMN"},
      {"mime", "image/png"},
      {"bytes", 42},
      {"time", {{"created", 1}, {"updated", 2}}},
      {"size", {{"width", 10}, {"height", 20}}},
      {"durationMs", 500},
  };
  const auto decoded = decode<blob_store::Info>(image);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().type == blob_store::Kind::image);
  REQUIRE(decoded.value().size.has_value());
  REQUIRE_FALSE(decoded.value().durationMs.has_value());

  const Json encoded = encode(decoded.value());
  REQUIRE(encoded.contains("size"));
  REQUIRE_FALSE(encoded.contains("durationMs"));
}
