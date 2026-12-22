#include "schema/config/media.hpp"

namespace lazycode::schema {
namespace cfg_media = config::media;

cfg_media::Image Codec<cfg_media::Image>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_media::Image out;
  out.auto_resize = fields.optional<bool>("auto_resize");
  out.max_width = fields.optional<int64_t>("max_width");
  if (out.max_width && *out.max_width <= 0) fields.fail("max_width", "expected a positive integer");
  out.max_height = fields.optional<int64_t>("max_height");
  if (out.max_height && *out.max_height <= 0) fields.fail("max_height", "expected a positive integer");
  out.max_base64_bytes = fields.optional<int64_t>("max_base64_bytes");
  if (out.max_base64_bytes && *out.max_base64_bytes <= 0)
    fields.fail("max_base64_bytes", "expected a positive integer");
  return out;
}

Json Codec<cfg_media::Image>::encode(const cfg_media::Image &value) {
  Json out = Json::object();
  put(out, "auto_resize", value.auto_resize);
  put(out, "max_width", value.max_width);
  put(out, "max_height", value.max_height);
  put(out, "max_base64_bytes", value.max_base64_bytes);
  return out;
}

cfg_media::Info Codec<cfg_media::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_media::Info out;
  out.image = fields.optional<cfg_media::Image>("image");
  return out;
}

Json Codec<cfg_media::Info>::encode(const cfg_media::Info &value) {
  Json out = Json::object();
  put(out, "image", value.image);
  return out;
}

}  // namespace lazycode::schema
