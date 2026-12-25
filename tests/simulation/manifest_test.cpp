#include <catch2/catch_test_macros.hpp>

#include <string>

#include "simulation/manifest.hpp"

using namespace lazycode;
using namespace lazycode::simulation::manifest;

namespace {

ResolveInput fixtureInput(const Json &document) {
  ResolveInput input;
  input.opencodeDrive = "test-instance";
  input.driveRegistryDir = "/tmp/drive";
  input.readFileString = [body = document.dump()](const std::string &) -> ReadResult {
    return ReadResult::ok(body);
  };
  return input;
}

}  // namespace

TEST_CASE("loads and validates a Drive manifest through Effect services", "[drive-manifest]") {
  const Json document = {
      {"endpoints", {{"ui", "ws://127.0.0.1:41000"}, {"backend", "ws://127.0.0.1:41050"}}},
      {"viewport", {{"cols", 120}, {"rows", 50}}},
      {"recording", {{"timeline", "/tmp/drive/timeline.jsonl"}}},
  };
  const auto manifest = resolve(fixtureInput(document));
  REQUIRE(manifest.hasValue());
  REQUIRE(manifest->endpoints.ui == "ws://127.0.0.1:41000");
  REQUIRE(manifest->endpoints.backend == "ws://127.0.0.1:41050");
  REQUIRE(manifest->viewport == Viewport{120, 50});
  REQUIRE(manifest->recording == Recording{TimelineRecording{"/tmp/drive/timeline.jsonl"}});
}

TEST_CASE("accepts a Rune video recording manifest with optional fps", "[drive-manifest]") {
  for (const Json &recording : {Json{{"video", "/tmp/drive/recording.mp4"}, {"fps", 30}},
                                Json{{"video", "/tmp/drive/recording.mp4"}}}) {
    const Json document = {
        {"endpoints", {{"ui", "ws://127.0.0.1:41000"}, {"backend", "ws://127.0.0.1:41050"}}},
        {"recording", recording},
    };
    const auto manifest = resolve(fixtureInput(document));
    REQUIRE(manifest.hasValue());
    if (recording.contains("fps")) {
      REQUIRE(manifest->recording == Recording{VideoRecording{"/tmp/drive/recording.mp4", 30}});
    } else {
      REQUIRE(manifest->recording == Recording{VideoRecording{"/tmp/drive/recording.mp4", std::nullopt}});
    }
  }
}

TEST_CASE("accepts an explicit port 0, which asks the endpoint for a port of its own", "[drive-manifest]") {
  const Json document = {{"endpoints", {{"ui", "ws://127.0.0.1:0"}, {"backend", "ws://127.0.0.1:41050"}}}};
  const auto manifest = resolve(fixtureInput(document));
  REQUIRE(manifest.hasValue());
  REQUIRE(manifest->endpoints.ui == "ws://127.0.0.1:0");
}

TEST_CASE("reports schema-invalid manifests as typed decode failures", "[drive-manifest]") {
  for (const char *ui : {"https://example.com", "ws://127.0.0.1"}) {
    const Json document = {{"endpoints", {{"ui", ui}, {"backend", "ws://127.0.0.1:41050"}}}};
    const auto manifest = resolve(fixtureInput(document));
    REQUIRE_FALSE(manifest.hasValue());
    REQUIRE(manifest.error().reason == "decode");
    REQUIRE(manifest.error().path == "/tmp/drive/test-instance.json");
  }
  ResolveInput missing = fixtureInput(Json::object());
  missing.opencodeDrive = std::nullopt;
  REQUIRE_FALSE(resolve(missing).hasValue());
  REQUIRE(resolve(missing).error().reason == "config");
  ResolveInput special;
  special.opencodeDrive = "1";
  const auto defaultsResult = resolve(special);
  REQUIRE(defaultsResult.hasValue());
  REQUIRE(*defaultsResult == defaults);
}
