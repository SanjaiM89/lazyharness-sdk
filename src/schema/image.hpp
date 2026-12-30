#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/state.hpp"
#include "util/result.hpp"

namespace lazycode::schema::image {

constexpr std::int64_t DEFAULT_MAX_WIDTH = 2000;
constexpr std::int64_t DEFAULT_MAX_HEIGHT = 2000;
constexpr std::int64_t DEFAULT_MAX_BASE64_BYTES = 5 * 1024 * 1024;

struct Limits {
  bool autoResize = true;
  std::int64_t maxWidth = DEFAULT_MAX_WIDTH;
  std::int64_t maxHeight = DEFAULT_MAX_HEIGHT;
  std::int64_t maxBase64Bytes = DEFAULT_MAX_BASE64_BYTES;

  bool operator==(const Limits &) const = default;
};

// Partial limits passed to Editor::configure; omitted fields stay unchanged.
struct LimitsUpdate {
  std::optional<bool> autoResize;
  std::optional<std::int64_t> maxWidth;
  std::optional<std::int64_t> maxHeight;
  std::optional<std::int64_t> maxBase64Bytes;
};

class Editor {
 public:
  explicit Editor(Limits &limits) : limits_(&limits) {}
  void configure(const LimitsUpdate &update);

 private:
  Limits *limits_;
};

// A base64 image resource.
struct Content {
  std::string uri;
  std::string content;
  std::string encoding = "base64";
  std::string mime;

  bool operator==(const Content &) const = default;
};

enum class ErrorKind { ResizerUnavailable, Decode, Size };

struct Error {
  ErrorKind kind = ErrorKind::ResizerUnavailable;
  std::string resource;
  std::int64_t width = 0;
  std::int64_t height = 0;
  std::int64_t bytes = 0;
  std::int64_t maxWidth = 0;
  std::int64_t maxHeight = 0;
  std::int64_t maxBytes = 0;

  std::string message() const;
  bool operator==(const Error &) const = default;
};

struct ResizerInput {
  std::vector<std::uint8_t> bytes;
  std::string mime;
  Limits limits;
};

struct ResizerOutput {
  std::vector<std::uint8_t> bytes;
  std::string mime;
};

// A host-supplied resizer. Returning nothing keeps the original image.
// Throwing models a rejected/failed resizer and maps to ResizerUnavailable or
// SizeError after logging the failure.
using Resizer = std::function<std::optional<ResizerOutput>(const ResizerInput &)>;

using LogFields = std::map<std::string, std::string>;
using LogWarning = std::function<void(const std::string &event, const LogFields &fields)>;

// The host-resizer branch of Image.Service with transform/reload state and
// configured limits. The in-process Photon adapter stays with the runtime.
class Service {
 public:
  explicit Service(Resizer resizer, LogWarning warning = {});

  state::Registration transform(const std::function<void(Editor &)> &update, state::Registration *out = nullptr);
  void reload();
  [[nodiscard]] std::shared_ptr<const Limits> limits() const { return state_.get(); }

  Result<Content, Error> normalize(const std::string &resource, const Content &content) const;

 private:
  state::Interface<Limits, Editor> state_;
  Resizer resizer_;
  LogWarning warning_;
};

}  // namespace lazycode::schema::image
