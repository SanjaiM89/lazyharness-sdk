#pragma once

#include <cstdint>
#include <optional>

#include "schema/codec.hpp"

namespace lazycode::schema::config::media {

struct Image {
  std::optional<bool> auto_resize;
  std::optional<int64_t> max_width;
  std::optional<int64_t> max_height;
  std::optional<int64_t> max_base64_bytes;

  bool operator==(const Image &) const = default;
};

struct Info {
  std::optional<Image> image;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::media

namespace lazycode::schema {

template <>
struct Codec<config::media::Image> {
  static config::media::Image decode(const Json &value);
  static Json encode(const config::media::Image &value);
};

template <>
struct Codec<config::media::Info> {
  static config::media::Info decode(const Json &value);
  static Json encode(const config::media::Info &value);
};

}  // namespace lazycode::schema
