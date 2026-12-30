#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "schema/image.hpp"

namespace lazycode::schema::image_photon {

// Minimal photon-node surface used by PhotonNormalize.normalize. The wasm
// binding supplies the concrete implementation; tests supply an in-memory one.
class Photon {
 public:
  enum class SamplingFilter { Lanczos3 };

  class Image {
   public:
    virtual ~Image() = default;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual std::vector<std::uint8_t> rawPixels() const = 0;
    virtual std::vector<std::uint8_t> bytes() const = 0;
    virtual std::vector<std::uint8_t> bytesJpeg(int quality) const = 0;
  };

  virtual ~Photon() = default;
  virtual std::shared_ptr<Image> newFromByteslice(std::span<const std::uint8_t> bytes) = 0;
  virtual std::shared_ptr<Image> resize(const Image &image, int width, int height, SamplingFilter filter) = 0;
};

struct Size {
  std::int64_t width = 0;
  std::int64_t height = 0;
  std::int64_t bytes = 0;
  std::int64_t maxWidth = 0;
  std::int64_t maxHeight = 0;
  std::int64_t maxBytes = 0;

  bool operator==(const Size &) const = default;
};

struct Result {
  enum class Tag { Unchanged, Content, DecodeError, SizeError };
  Tag tag = Tag::Unchanged;
  std::optional<image::Content> content;
  std::optional<Size> size;

  bool operator==(const Result &) const = default;
};

// Normalizes one base64 image: decode, size checks, PNG passthrough rules,
// JPEG recompression when already fitting, and progressive resize with PNG or
// JPEG encoding under maxBase64Bytes. Exceptions from photon itself propagate,
// like a wasm panic.
Result normalize(Photon &photon, const image::Content &content, const image::Limits &limits);

// #photon-wasm providers. Node prefers OPENCODE_PHOTON_WASM_PATH (even an
// empty value) and otherwise resolves the photon-node package export; Bun
// returns the compiled-in file path; workerd returns an empty path, which
// means the resizer is unavailable.
std::string nodeWasmPath(const std::optional<std::string> &environmentOverride,
                         const std::function<std::string(const std::string &)> &resolvePackage);
std::string bunWasmPath(const std::string &compiledPath);
std::string workerdWasmPath();
bool available(const std::string &wasmPath);
// Throws "photon wasm is unavailable" when the path is empty.
void ensureAvailable(const std::string &wasmPath);

}  // namespace lazycode::schema::image_photon
