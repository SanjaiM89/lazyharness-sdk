#include <catch2/catch_test_macros.hpp>

#include <string>

#include "util/shared_cache.hpp"

using namespace lazycode::util::shared_cache;

TEST_CASE("shared cache fingerprint is the first 16 hex chars of sha256", "[shared-cache]") {
  CHECK(intervalMillis == 600000);
  // Empty secrets are hashed too, unlike provider gateway's optional secret helper.
  CHECK(fingerprint("") == "e3b0c44298fc1c14");
  CHECK(fingerprint("secret") == "2bb80d537b1da3e3");
  CHECK(fingerprint("poe-key") == "287d3a087aa4c3fd");
  CHECK(fingerprint("test-key") == "62af8704764faf8e");
  CHECK(fingerprint("secret").size() == 16);
  CHECK(fingerprint("secret") != fingerprint("secre2"));
}

TEST_CASE("shared cache transient classification counts network, timeouts and retry statuses", "[shared-cache]") {
  CHECK(transient(ErrorInfo{ErrorKind::timeout, 0}));
  CHECK(transient(ErrorInfo{ErrorKind::transport, 0}));
  CHECK_FALSE(transient(ErrorInfo{ErrorKind::other, 0}));
  CHECK_FALSE(transient(ErrorInfo{ErrorKind::other, 503}));

  // 408, 429, 500, 502, 503 and 504 are transient.
  for (const int status : {408, 429, 500, 502, 503, 504}) {
    CHECK(transientStatus(status));
    CHECK(transient(ErrorInfo{ErrorKind::status, status}));
  }
  // Other statuses are not.
  for (const int status : {0, 200, 400, 401, 403, 404, 409, 422, 499, 501, 505}) {
    CHECK_FALSE(transientStatus(status));
    CHECK_FALSE(transient(ErrorInfo{ErrorKind::status, status}));
  }
}
