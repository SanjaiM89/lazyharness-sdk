#include <catch2/catch_test_macros.hpp>

#include "schema/generate.hpp"

using namespace lazycode::schema;
namespace gen = lazycode::schema::generate;

TEST_CASE("Generate.File and ImageFile validate data and mime", "[generate]") {
  const Json file = {{"data", "aGVsbG8="}, {"mime", "text/plain"}, {"name", "a.txt"}};
  const auto decoded = decode<gen::File>(file);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == file);

  Json bad = file;
  bad["data"] = "not base64!";
  REQUIRE_FALSE(decode<gen::File>(bad).hasValue());

  const Json image = {{"data", "aGVsbG8="}, {"mime", "image/png"}};
  const auto decodedImage = decode<gen::ImageFile>(image);
  REQUIRE(decodedImage.hasValue());
  REQUIRE(encode(decodedImage.value()) == image);
  bad = image;
  bad["mime"] = "text/plain";
  REQUIRE_FALSE(decode<gen::ImageFile>(bad).hasValue());
}

TEST_CASE("Generate.ImageRequest round-trips and validates aspect", "[generate]") {
  const Json value = {{"model", {{"id", "m"}, {"providerID", "p"}}},
                      {"prompt", "a cat"},
                      {"n", 2},
                      {"aspect", "16:9"},
                      {"resolution", "2K"}};
  const auto decoded = decode<gen::ImageRequest>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["aspect"] = "-16:9";
  REQUIRE_FALSE(decode<gen::ImageRequest>(bad).hasValue());
  bad = value;
  bad["n"] = 0;
  REQUIRE_FALSE(decode<gen::ImageRequest>(bad).hasValue());
  REQUIRE(gen::isValidImageAspect("1.5:2"));
  REQUIRE_FALSE(gen::isValidImageAspect("16:9:3"));
}

TEST_CASE("Generate.VideoJob variants round-trip", "[generate]") {
  const Json running = {{"id", "video_0123456789ababcdefghijklmn"}, {"status", "running"}};
  const auto decodedRunning = decode<gen::VideoJob>(running);
  REQUIRE(decodedRunning.hasValue());
  REQUIRE(encode(decodedRunning.value()) == running);

  const Json error = {{"id", "video_0123456789ababcdefghijklmn"},
                      {"status", "error"},
                      {"error", "boom"},
                      {"reason", "cancelled"}};
  const auto decodedError = decode<gen::VideoJob>(error);
  REQUIRE(decodedError.hasValue());
  REQUIRE(encode(decodedError.value()) == error);

  Json bad = error;
  bad["id"] = "video_short";
  REQUIRE_FALSE(decode<gen::VideoJob>(bad).hasValue());
  REQUIRE(gen::isValidVideoID(gen::createVideoID()));
}

TEST_CASE("Generate.SpeechRequest validates text and speed", "[generate]") {
  const Json value = {{"model", {{"id", "m"}, {"providerID", "p"}}}, {"text", "hello"}, {"speed", 1.5}};
  const auto decoded = decode<gen::SpeechRequest>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["text"] = "";
  REQUIRE_FALSE(decode<gen::SpeechRequest>(bad).hasValue());
  bad = value;
  bad["speed"] = 0;
  REQUIRE_FALSE(decode<gen::SpeechRequest>(bad).hasValue());
}

TEST_CASE("Generate.DecisionRequest and result round-trip", "[generate]") {
  const Json request = {{"model", {{"id", "m"}, {"providerID", "p"}}},
                        {"input", Json::array({Json{{"type", "text"}, {"text", "evidence"}}})},
                        {"questions",
                         Json::array({Json{{"type", "choice"},
                                            {"name", "q1"},
                                            {"instructions", "pick"},
                                            {"choices", Json::array({Json{{"value", true}, {"description", "yes"}}})}}})}};
  const auto decodedRequest = decode<gen::DecisionRequest>(request);
  REQUIRE(decodedRequest.hasValue());
  REQUIRE(encode(decodedRequest.value()) == request);

  const Json result = {{"answers",
                        Json::array({Json{{"type", "predicate"}, {"name", "q1"}, {"probability", 0.5}},
                                     Json{{"type", "error"}, {"name", "q2"}, {"reason", "refusal"}}})}};
  const auto decodedResult = decode<gen::DecisionResult>(result);
  REQUIRE(decodedResult.hasValue());
  REQUIRE(encode(decodedResult.value()) == result);

  Json bad = result;
  bad["answers"][0]["probability"] = 1.5;
  REQUIRE_FALSE(decode<gen::DecisionResult>(bad).hasValue());
  bad = request;
  bad["questions"] = Json::array();
  REQUIRE_FALSE(decode<gen::DecisionRequest>(bad).hasValue());
}
