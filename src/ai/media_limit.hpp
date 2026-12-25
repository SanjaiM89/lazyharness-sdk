#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "schema/model.hpp"

namespace lazycode::ai::media_limit {

enum class MediaKind { image, pdf, video, audio };

inline constexpr std::array<MediaKind, 4> KINDS{MediaKind::image, MediaKind::pdf, MediaKind::video, MediaKind::audio};

inline constexpr std::string_view toString(MediaKind kind) {
  switch (kind) {
    case MediaKind::image: return "image";
    case MediaKind::pdf: return "pdf";
    case MediaKind::video: return "video";
    case MediaKind::audio: return "audio";
  }
  return "";
}

struct ParseResult {
  std::vector<MediaKind> kinds;
  std::optional<int> max;

  bool operator==(const ParseResult &) const = default;
};

// Extracts which media kind(s) and optional numeric cap a provider media-limit
// error reported.
ParseResult parseMediaCountLimit(const std::string &message);

struct Window {
  std::int64_t trigger = 0;
  std::int64_t target = 0;

  bool operator==(const Window &) const = default;
};

struct MediaCounts {
  int image = 0;
  int pdf = 0;
  int video = 0;
  int audio = 0;

  [[nodiscard]] int operator[](MediaKind kind) const {
    switch (kind) {
      case MediaKind::image: return image;
      case MediaKind::pdf: return pdf;
      case MediaKind::video: return video;
      case MediaKind::audio: return audio;
    }
    return 0;
  }

  int &operator[](MediaKind kind) {
    switch (kind) {
      case MediaKind::image: return image;
      case MediaKind::pdf: return pdf;
      case MediaKind::video: return video;
      case MediaKind::audio: return audio;
    }
    return image;
  }

  bool operator==(const MediaCounts &) const = default;
};

struct Bounds {
  std::optional<std::map<MediaKind, Window>> counts;
  std::optional<Window> totalBytes;

  bool operator==(const Bounds &) const = default;
};

// The parts of SessionRunnerModel.Resolved that media limits key on.
struct Resolved {
  ::lazycode::schema::model::Ref ref;
  struct Model {
    struct Api {
      std::optional<api::BaseURL> baseURL;
    } api;
  } model;
};

// Learned per-route and per-session media caps.
class Service {
 public:
  // Returns learned caps, or nullopt when none apply.
  [[nodiscard]] std::optional<Bounds> bounds(const std::string &sessionID, const Resolved &resolved) const;

  // Records a provider media-count rejection; returns true when the retry will
  // send fewer items.
  bool recordCountFailure(const std::string &sessionID, const Resolved &resolved, const std::string &message,
                          const MediaCounts &sent);

  // Tightens the session's inline media byte budget for this route after a
  // payload-too-large rejection.
  bool recordPayloadFailure(const std::string &sessionID, const Resolved &resolved, std::int64_t sentBytes);

  // Clears a session's learned per-session media caps after compaction shrinks
  // its history.
  void clearSession(const std::string &sessionID);

 private:
  std::map<std::string, std::map<MediaKind, Window>> routeCounts_;
  std::map<std::string, std::map<std::string, Bounds>> sessions_;
};

}  // namespace lazycode::ai::media_limit
