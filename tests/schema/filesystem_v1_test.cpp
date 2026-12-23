#include <catch2/catch_test_macros.hpp>

#include "schema/filesystem_v1.hpp"

using namespace lazycode::schema;

TEST_CASE("FileSystemV1 edited event round-trips", "[filesystem-v1]") {
  namespace fv1 = lazycode::schema::filesystem_v1;
  REQUIRE(fv1::events::Definitions().size() == 1);
  const Json value = {{"file", "/project/a.txt"}};
  const auto decoded = fv1::events::Edited().decodeData(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(fv1::events::Edited().encodeData(decoded.value()) == value);
}
