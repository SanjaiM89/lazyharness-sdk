#include "schema/image_photon.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "util/base64.hpp"

namespace lazycode::schema::image_photon {

namespace {

constexpr std::int64_t PNG_PASSTHROUGH_MAX_BASE64_BYTES = 384 * 1024;
constexpr std::int64_t SMALL_PNG_MAX_PIXELS = 256 * 256;
constexpr int JPEG_QUALITIES[] = {80, 70, 55, 40};

std::int64_t base64Length(std::size_t byteCount) {
  return static_cast<std::int64_t>((byteCount + 2) / 3 * 4);
}

std::int64_t jsRound(double value) { return static_cast<std::int64_t>(std::floor(value + 0.5)); }

bool hasTransparency(const std::vector<std::uint8_t> &pixels, int width, int height) {
  const int columns = std::min(64, width);
  const int rows = std::min(64, height);
  if (columns <= 0 || rows <= 0) return false;
  int transparent = 0;
  for (int row = 0; row < rows; ++row) {
    const int y = static_cast<int>(std::floor(((row + 0.5) * height) / rows));
    for (int column = 0; column < columns; ++column) {
      const int x = static_cast<int>(std::floor(((column + 0.5) * width) / columns));
      const std::size_t index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                                 static_cast<std::size_t>(x)) *
                                    4 +
                                3;
      if (index < pixels.size() && pixels[index] < 250) ++transparent;
    }
  }
  return static_cast<double>(transparent) / static_cast<double>(columns * rows) > 0.05;
}

Size sizeInfo(std::int64_t width, std::int64_t height, std::int64_t bytes, const image::Limits &limits) {
  return Size{width, height, bytes, limits.maxWidth, limits.maxHeight, limits.maxBase64Bytes};
}

Result contentResult(const image::Content &content, std::vector<std::uint8_t> bytes, const std::string &mime) {
  image::Content output = content;
  output.content = util::bytesToBase64(bytes);
  output.encoding = "base64";
  output.mime = mime;
  Result result;
  result.tag = Result::Tag::Content;
  result.content = std::move(output);
  return result;
}

}  // namespace

Result normalize(Photon &photon, const image::Content &content, const image::Limits &limits) {
  std::vector<std::uint8_t> raw;
  try {
    raw = util::base64ToBytes(content.content);
  } catch (const std::invalid_argument &) {
    Result result;
    result.tag = Result::Tag::DecodeError;
    return result;
  }
  if (raw.empty()) {
    Result result;
    result.tag = Result::Tag::DecodeError;
    return result;
  }

  std::shared_ptr<Photon::Image> decoded;
  try {
    decoded = photon.newFromByteslice(raw);
  } catch (...) {
    Result result;
    result.tag = Result::Tag::DecodeError;
    return result;
  }
  if (!decoded) {
    Result result;
    result.tag = Result::Tag::DecodeError;
    return result;
  }

  const int width = decoded->width();
  const int height = decoded->height();
  const std::int64_t bytes = static_cast<std::int64_t>(content.content.size());
  const Result sizeError = [&] {
    Result result;
    result.tag = Result::Tag::SizeError;
    result.size = sizeInfo(width, height, bytes, limits);
    return result;
  }();
  const bool fits = width <= limits.maxWidth && height <= limits.maxHeight && bytes <= limits.maxBase64Bytes;
  const bool smallPng = bytes <= PNG_PASSTHROUGH_MAX_BASE64_BYTES ||
                        static_cast<std::int64_t>(width) * height <= SMALL_PNG_MAX_PIXELS;
  if (fits && (!limits.autoResize || content.mime != "image/png" || smallPng)) {
    Result result;
    result.tag = Result::Tag::Unchanged;
    return result;
  }
  if (!limits.autoResize) return sizeError;

  const bool transparent = content.mime != "image/jpeg" && hasTransparency(decoded->rawPixels(), width, height);
  if (fits) {
    if (transparent) {
      Result result;
      result.tag = Result::Tag::Unchanged;
      return result;
    }
    const std::vector<std::uint8_t> jpeg = decoded->bytesJpeg(JPEG_QUALITIES[0]);
    if (base64Length(jpeg.size()) < bytes) return contentResult(content, jpeg, "image/jpeg");
    Result result;
    result.tag = Result::Tag::Unchanged;
    return result;
  }

  const double scale = std::min({1.0, static_cast<double>(limits.maxWidth) / width,
                                 static_cast<double>(limits.maxHeight) / height});
  std::vector<std::pair<int, int>> sizes;
  for (int step = 0; step < 32; ++step) {
    int nextWidth;
    int nextHeight;
    if (sizes.empty()) {
      nextWidth = static_cast<int>(std::max<std::int64_t>(1, jsRound(width * scale)));
      nextHeight = static_cast<int>(std::max<std::int64_t>(1, jsRound(height * scale)));
    } else {
      const auto previous = sizes.back();
      nextWidth = previous.first == 1 ? 1 : std::max(1, static_cast<int>(std::floor(previous.first * 0.75)));
      nextHeight = previous.second == 1 ? 1 : std::max(1, static_cast<int>(std::floor(previous.second * 0.75)));
    }
    const bool duplicate = std::any_of(sizes.begin(), sizes.end(), [&](const auto &item) {
      return item.first == nextWidth && item.second == nextHeight;
    });
    if (duplicate) break;
    sizes.emplace_back(nextWidth, nextHeight);
  }

  for (const auto &[targetWidth, targetHeight] : sizes) {
    std::shared_ptr<Photon::Image> resized = decoded;
    if (targetWidth != width || targetHeight != height) {
      resized = photon.resize(*decoded, targetWidth, targetHeight, Photon::SamplingFilter::Lanczos3);
    }
    const bool pngFirst = transparent ||
                          static_cast<std::int64_t>(targetWidth) * targetHeight <= SMALL_PNG_MAX_PIXELS;
    auto tryEncoder = [&](const std::string &mime, const std::function<std::vector<std::uint8_t>()> &encode)
        -> std::optional<Result> {
      std::vector<std::uint8_t> candidate = encode();
      if (base64Length(candidate.size()) <= limits.maxBase64Bytes) {
        return contentResult(content, std::move(candidate), mime);
      }
      return std::nullopt;
    };

    if (pngFirst) {
      if (auto result = tryEncoder("image/png", [&] { return resized->bytes(); })) return *result;
      for (const int quality : JPEG_QUALITIES) {
        if (auto result = tryEncoder("image/jpeg", [&] { return resized->bytesJpeg(quality); })) return *result;
      }
    } else {
      for (const int quality : JPEG_QUALITIES) {
        if (auto result = tryEncoder("image/jpeg", [&] { return resized->bytesJpeg(quality); })) return *result;
      }
      if (auto result = tryEncoder("image/png", [&] { return resized->bytes(); })) return *result;
    }
  }
  return sizeError;
}

std::string nodeWasmPath(const std::optional<std::string> &environmentOverride,
                         const std::function<std::string(const std::string &)> &resolvePackage) {
  if (environmentOverride) return *environmentOverride;
  return resolvePackage("@silvia-odwyer/photon-node/photon_rs_bg.wasm");
}

std::string bunWasmPath(const std::string &compiledPath) { return compiledPath; }

std::string workerdWasmPath() { return {}; }

bool available(const std::string &wasmPath) { return !wasmPath.empty(); }

void ensureAvailable(const std::string &wasmPath) {
  if (!available(wasmPath)) throw std::runtime_error("photon wasm is unavailable");
}

}  // namespace lazycode::schema::image_photon
