#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/media_limit.hpp"
#include "ai/model_request_media.hpp"
#include "ai/schema/messages.hpp"

using namespace lazycode::ai;
using namespace lazycode::ai::media_limit;
using namespace lazycode::ai::model_request_media;

namespace {

schema::Message mediaMessage(media::Asset asset, std::optional<std::string> filename = std::nullopt) {
  schema::UserMessage message;
  message.content.push_back(schema::MediaPart{std::move(asset), std::move(filename), std::nullopt, std::nullopt});
  return message;
}

schema::Message imageMessage(int n) {
  return mediaMessage(media::base64("AAAA", "image/png"), std::to_string(n) + ".png");
}

bool firstPartIsText(const schema::Message &message) {
  const auto *user = std::get_if<schema::UserMessage>(&message);
  if (!user || user->content.empty()) return false;
  return std::holds_alternative<schema::TextPart>(user->content.front());
}

const schema::TextPart &firstTextPart(const schema::Message &message) {
  const auto &user = std::get<schema::UserMessage>(message);
  return std::get<schema::TextPart>(user.content.front());
}

int removedCount(const std::vector<schema::Message> &messages) {
  int count = 0;
  for (const auto &message : messages) {
    if (firstPartIsText(message)) ++count;
  }
  return count;
}

std::optional<Window> imageWindow(const std::optional<Bounds> &bounds) {
  if (!bounds || !bounds->counts) return std::nullopt;
  const auto found = bounds->counts->find(MediaKind::image);
  if (found == bounds->counts->end()) return std::nullopt;
  return found->second;
}

std::optional<Window> window(std::int64_t trigger, std::int64_t target) {
  return std::optional<Window>(Window{trigger, target});
}

MediaCounts counts(int image, int pdf, int video, int audio) {
  return MediaCounts{image, pdf, video, audio};
}

}  // namespace

TEST_CASE("extracts media kind and numeric cap across provider wordings", "[media-limit]") {
  struct Case {
    const char *message;
    std::vector<MediaKind> kinds;
    std::optional<int> max;
  };
  const std::vector<Case> cases = {
      {"Invalid data for image - reason too many images in request (max 32)", {MediaKind::image}, 32},
      {"Too many images in request: 35 > 30", {MediaKind::image}, 30},
      {"[invalid_request_error] request contains 52 images, exceeding the maximum of 50 allowed per request",
       {MediaKind::image}, 50},
      {"Total number of images exceeds the maximum allowed of 20.", {MediaKind::image}, 20},
      {"too many images: maximum allowed for model gemini-4-neon is 10, got 12", {MediaKind::image}, 10},
      {"At most 8 image(s) may be provided in one prompt.", {MediaKind::image}, 8},
      {"[invalid_parameter] Image count exceeds limit: 101 (max: 100)", {MediaKind::image}, 100},
      {"Exceeded maximum number of images (50) allowed in the request.", {MediaKind::image}, 50},
      {".messages[24]: Too many images: max 600 images per request, got 601", {MediaKind::image}, 600},
      {"The request failed because the number of the input image (54) exceeds the limit (50).",
       {MediaKind::image}, 50},
      {"This turn adds 111 images; this model takes at most 4 new images per turn.", {MediaKind::image}, 4},
      {"At most 8 images per request (MAX_IMAGES).", {MediaKind::image}, 8},
      {"Too many PDFs in request: 6 > 3", {MediaKind::pdf}, 3},
      {"[too_many_videos] A request may include one video, earlier messages included.", {MediaKind::video}, 1},
      {"Too much media: 0 document pages + 102 images > 100", {MediaKind::pdf, MediaKind::image}, 100},
      {"too many images and documents: 104 + 1 > 100", {MediaKind::pdf, MediaKind::image}, 100},
      {"Too many images in request. Max is 10.", {MediaKind::image}, 10},
      {"Too many images<h1>413</h1>", {MediaKind::image}, std::nullopt},
      {"Request contains too many images", {MediaKind::image}, std::nullopt},
      {"too much media", {MediaKind::image, MediaKind::pdf, MediaKind::video, MediaKind::audio}, std::nullopt},
  };
  for (const auto &item : cases) {
    INFO(item.message);
    REQUIRE(parseMediaCountLimit(item.message) == ParseResult{item.kinds, item.max});
  }
}

TEST_CASE("applies count hysteresis so following turns keep a stable trimmed prefix", "[media-limit]") {
  Bounds overrides;
  overrides.counts = std::map<MediaKind, Window>{{MediaKind::image, Window{4, 3}}};

  std::vector<schema::Message> five;
  for (int i = 0; i < 5; ++i) five.push_back(imageMessage(i));
  REQUIRE(removedCount(boundMedia(five, overrides)) == 2);
  REQUIRE(measureMedia(boundMedia(five, overrides)).counts.image == 3);

  // Adding a 6th image leaves 4 retained (<= trigger 4), so the removed prefix does not move.
  auto six = five;
  six.push_back(imageMessage(5));
  REQUIRE(removedCount(boundMedia(six, overrides)) == 2);
  REQUIRE(measureMedia(boundMedia(six, overrides)).counts.image == 4);

  // A 7th image crosses trigger 4 and trims down to target 3.
  auto seven = six;
  seven.push_back(imageMessage(6));
  REQUIRE(removedCount(boundMedia(seven, overrides)) == 4);
  REQUIRE(measureMedia(boundMedia(seven, overrides)).counts.image == 3);
}

TEST_CASE("remote images count toward image limits but not inline byte limits", "[media-limit]") {
  const auto url = mediaMessage(media::url("https://example.com/a.png", "image/png"));
  const auto ref = mediaMessage(media::ref("openai", "file-1", "image/png"));
  const auto first = mediaMessage(media::base64("AAAA", "image/png"));
  const auto last = mediaMessage(media::base64("BBBB", "image/png"));
  const std::vector<schema::Message> messages = {url, ref, first, last};

  Bounds byteOverrides;
  byteOverrides.totalBytes = Window{7, 4};
  const auto bytes = boundMedia(messages, byteOverrides);
  REQUIRE(bytes[0] == url);
  REQUIRE(bytes[1] == ref);
  REQUIRE(firstPartIsText(bytes[2]));
  REQUIRE(bytes[3] == last);

  Bounds countOverrides;
  countOverrides.counts = std::map<MediaKind, Window>{{MediaKind::image, Window{3, 2}}};
  const auto count = boundMedia(messages, countOverrides);
  REQUIRE(firstPartIsText(count[0]));
  REQUIRE(firstPartIsText(count[1]));
  REQUIRE(count[2] == first);
  REQUIRE(count[3] == last);
}

TEST_CASE("totalBytes drops a single oversized file while keeping a smaller follow-up file", "[media-limit]") {
  const auto huge = mediaMessage(media::base64(std::string(1000, 'a'), "application/pdf"), "big.pdf");
  const auto small = mediaMessage(media::base64(std::string(100, 'a'), "image/png"), "small.png");
  Bounds overrides;
  overrides.totalBytes = Window{999, 499};

  const auto first = boundMedia({huge}, overrides);
  REQUIRE(measureMedia(first).bytes == 0);
  REQUIRE(firstPartIsText(first[0]));
  REQUIRE(firstTextPart(first[0]).text.find("PDF was removed") != std::string::npos);

  const auto second = boundMedia({huge, small}, overrides);
  REQUIRE(firstPartIsText(second[0]));
  REQUIRE(second[1] == small);
  REQUIRE(measureMedia(second).bytes == 100);
}

TEST_CASE("shares explicit request caps across the route, while keeping unnumbered halving and per-turn caps per session",
          "[media-limit]") {
  Resolved resolved;
  resolved.ref.providerID = "gateway";
  resolved.ref.id = "vision";
  resolved.model.api.baseURL = std::string("https://gateway.test/v1");
  const std::string s1 = "ses_media_1";
  const std::string s2 = "ses_media_2";

  Service limits;
  // Unnumbered rejection halves only for s1 and clears on compaction.
  REQUIRE(limits.recordCountFailure(s1, resolved, "Request contains too many images", counts(10, 0, 0, 0)));
  REQUIRE(imageWindow(limits.bounds(s1, resolved)) == window(5, 3));
  REQUIRE_FALSE(limits.bounds(s2, resolved).has_value());

  // Explicit per-turn cap also stays scoped to s1.
  REQUIRE(limits.recordCountFailure(s1, resolved, "this model takes at most 4 new images per turn",
                                    counts(5, 0, 0, 0)));
  REQUIRE(imageWindow(limits.bounds(s1, resolved)) == window(4, 3));
  REQUIRE_FALSE(limits.bounds(s2, resolved).has_value());

  limits.clearSession(s1);
  REQUIRE_FALSE(limits.bounds(s1, resolved).has_value());

  // Explicit per-message cap stays scoped to (session, route) and does not leak across models.
  Resolved otherModel;
  otherModel.ref.providerID = "other";
  otherModel.ref.id = "vision-2";
  otherModel.model.api.baseURL = std::string("https://other.test/v1");
  REQUIRE(limits.recordCountFailure(s1, resolved, "at most 2 images per message", counts(3, 0, 0, 0)));
  REQUIRE(imageWindow(limits.bounds(s1, resolved)) == window(2, 1));
  REQUIRE_FALSE(limits.bounds(s1, otherModel).has_value());
  limits.clearSession(s1);

  // Explicit per-request cap is shared across both sessions on the route; an in-flight second session
  // that sent 33 images retries against 32 instead of double-halving to 16.
  REQUIRE(limits.recordCountFailure(s1, resolved, "too many images in request (max 32)", counts(33, 0, 0, 0)));
  REQUIRE(limits.recordCountFailure(s2, resolved, "too many images in request (max 32)", counts(33, 0, 0, 0)));
  REQUIRE(imageWindow(limits.bounds(s2, resolved)) == window(32, 24));
  limits.clearSession(s1);
  REQUIRE(imageWindow(limits.bounds(s1, resolved)) == window(32, 24));

  // Session payload byte caps are also scoped per route so switching models clears them immediately.
  REQUIRE(limits.recordPayloadFailure(s1, resolved, 1000));
  REQUIRE(limits.bounds(s1, resolved)->totalBytes == window(999, 499));
  REQUIRE_FALSE(limits.bounds(s1, otherModel).has_value());
}
