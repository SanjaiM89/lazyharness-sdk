#include "ai/media.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>

#include "util/base64.hpp"

namespace lazycode::ai::media {

namespace {

std::string lowercase(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool startsWithIgnoreCase(std::string_view value, std::string_view prefix) {
  if (value.size() < prefix.size()) return false;
  return lowercase(value.substr(0, prefix.size())) == lowercase(prefix);
}

bool looksLikeBase64(const std::string &value) {
  static const std::regex pattern(R"(^[A-Za-z0-9+/\-_\s]*={0,2}\s*$)");
  return std::regex_match(value, pattern);
}

std::optional<std::string> sniffBase64(const std::string &value) {
  try {
    const auto head = lazycode::util::base64ToBytes(std::string_view(value).substr(0, 64));
    if (head.empty()) return std::nullopt;
    return utils::media_type::detectMediaType(head);
  } catch (...) {
    return std::nullopt;
  }
}

std::optional<std::pair<std::string, std::string>> dataUrlParts(const std::string &value) {
  static const std::regex pattern(R"(^data:([^;,]+)(?:;[^,]*)*;base64,([\s\S]*)$)", std::regex::icase);
  std::smatch match;
  if (!std::regex_match(value, match, pattern)) return std::nullopt;
  return std::pair<std::string, std::string>(match[1].str(), match[2].str());
}

schema::AIError invalid(const std::string &message) {
  schema::InvalidRequest reason;
  reason.message = message;
  return schema::AIError{reason, std::nullopt};
}

}  // namespace

std::string_view tag(const Source &source) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, BytesSource>) return "bytes";
        else if constexpr (std::is_same_v<T, Base64Source>) return "base64";
        else if constexpr (std::is_same_v<T, UrlSource>) return "url";
        else return "ref";
      },
      source);
}

std::optional<std::string> mediaTypeOf(const Source &source) {
  return std::visit([](const auto &item) -> std::optional<std::string> { return item.mediaType; }, source);
}

bool isValidAspectRatio(std::string_view value) {
  static const std::regex pattern(R"(^\d+(?:\.\d+)?:\d+(?:\.\d+)?$)");
  return std::regex_match(std::string(value), pattern);
}

std::string_view toString(Kind value) {
  switch (value) {
    case Kind::image: return "image";
    case Kind::video: return "video";
    case Kind::audio: return "audio";
    case Kind::document: return "document";
    case Kind::other: return "other";
  }
  return "other";
}

std::optional<Kind> kindFromString(std::string_view value) {
  if (value == "image") return Kind::image;
  if (value == "video") return Kind::video;
  if (value == "audio") return Kind::audio;
  if (value == "document") return Kind::document;
  if (value == "other") return Kind::other;
  return std::nullopt;
}

Kind kindOf(std::string_view mediaType) {
  const std::string lower = lowercase(mediaType);
  if (lower.starts_with("image/")) return Kind::image;
  if (lower.starts_with("video/")) return Kind::video;
  if (lower.starts_with("audio/")) return Kind::audio;
  if (lower == "application/pdf" || lower.starts_with("text/")) return Kind::document;
  return Kind::other;
}

Asset::Asset(Input input)
    : source(std::move(input.source)),
      info(std::move(input.info)),
      native(std::move(input.native)),
      state_(media_state::newState()) {
  if (const auto declared = mediaTypeOf(source)) {
    mediaType = *declared;
  } else if (const auto *raw = std::get_if<BytesSource>(&source)) {
    mediaType = utils::media_type::detectMediaType(raw->data).value_or(std::string(OCTET_STREAM));
  } else {
    mediaType = std::string(OCTET_STREAM);
  }
  if (std::holds_alternative<UrlSource>(source)) state_->headers = std::move(input.headers);
}

media_state::AssetState &Asset::state() const { return media_state::stateOf(state_); }

std::optional<double> Asset::expiresAt() const {
  return std::visit(
      [](const auto &item) -> std::optional<double> {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, UrlSource>) return item.expiresAt;
        else return std::nullopt;
      },
      source);
}

std::optional<Inline> Asset::inline_() const {
  std::string encoded;
  if (const auto *raw = std::get_if<BytesSource>(&source)) {
    auto &cached = state();
    if (!cached.base64) cached.base64 = lazycode::util::bytesToBase64(raw->data);
    encoded = *cached.base64;
  } else if (const auto *declared = std::get_if<Base64Source>(&source)) {
    encoded = declared->data;
  } else {
    return std::nullopt;
  }
  const std::string type = lowercase(mediaType);
  return Inline{type, encoded, "data:" + type + ";base64," + encoded};
}

Json Asset::toJSON() const {
  Json out = Json::object();
  out["source"] = lazycode::schema::encodeValue(source);
  if (info) out["info"] = lazycode::schema::encodeValue(*info);
  lazycode::schema::put(out, "native", native);
  return out;
}

Asset from(Source source, AssetOptions options) {
  return Asset(Asset::Input{std::move(source), std::move(options.info), std::move(options.native),
                            std::move(options.headers)});
}

Asset bytes(const std::vector<uint8_t> &data, std::optional<std::string> mediaType, AssetOptions options) {
  const std::string type = mediaType ? *mediaType
                                    : utils::media_type::detectMediaType(data).value_or(std::string(OCTET_STREAM));
  return from(BytesSource{data, type}, std::move(options));
}

Asset base64(const std::string &data, const std::string &mediaType, AssetOptions options) {
  return from(Base64Source{data, mediaType}, std::move(options));
}

Asset url(const std::string &value, std::optional<std::string> mediaType, std::optional<double> expiresAt,
          AssetOptions options) {
  return from(UrlSource{value, std::move(mediaType), expiresAt}, std::move(options));
}

Asset ref(const schema::ProviderID &provider, const std::string &id, std::optional<std::string> mediaType,
          AssetOptions options) {
  return from(RefSource{provider, id, std::move(mediaType)}, std::move(options));
}

std::optional<Asset> parseDataUrl(const std::string &value, AssetOptions options) {
  const auto parts = dataUrlParts(value);
  if (!parts) return std::nullopt;
  return base64(parts->second, parts->first, std::move(options));
}

lazycode::Result<Asset, schema::AIError> fromDataUrl(const std::string &dataUrl, AssetOptions options) {
  auto asset = parseDataUrl(dataUrl, std::move(options));
  if (!asset) return lazycode::Result<Asset, schema::AIError>::err(invalid("Media data URLs must contain a MIME type and base64 data"));
  return lazycode::Result<Asset, schema::AIError>::ok(*asset);
}

Asset fromToolFile(const std::string &uri, const std::string &mime) {
  if (auto parsed = parseDataUrl(uri)) {
    Source source = parsed->source;
    std::visit([&](auto &item) { item.mediaType = mime; }, source);
    return from(std::move(source), AssetOptions{parsed->info, parsed->native, std::nullopt});
  }
  if (uri.find("://") != std::string::npos) return url(uri, mime);
  return base64(uri, mime);
}

bool isImageAsset(const Asset &asset) {
  if (asset.kind() == Kind::image) return true;
  const bool remote = std::holds_alternative<UrlSource>(asset.source) || std::holds_alternative<RefSource>(asset.source);
  return remote && !mediaTypeOf(asset.source).has_value();
}

lazycode::Result<Asset, schema::AIError> make(const Input &input, std::optional<std::string> mediaType) {
  using Result = lazycode::Result<Asset, schema::AIError>;
  if (const auto *asset = std::get_if<Asset>(&input)) return Result::ok(*asset);
  if (const auto *raw = std::get_if<std::vector<uint8_t>>(&input)) {
    const auto detected = mediaType ? mediaType : utils::media_type::detectMediaType(*raw);
    if (!detected) return Result::err(invalid("Media data needs a mediaType because its type cannot be detected"));
    return Result::ok(bytes(*raw, *detected));
  }
  const std::string &value = std::get<std::string>(input);
  if (startsWithIgnoreCase(value, "data:")) {
    const auto parts = dataUrlParts(value);
    if (!parts) return Result::err(invalid("Media data URLs must contain a MIME type and base64 data"));
    return Result::ok(base64(parts->second, mediaType.value_or(parts->first)));
  }
  if (startsWithIgnoreCase(value, "http://") || startsWithIgnoreCase(value, "https://")) {
    return Result::ok(url(value, mediaType));
  }
  if (!looksLikeBase64(value)) {
    return Result::err(invalid("Media strings must be base64, a data URL or an http(s) URL; read files with ai.file"));
  }
  if (mediaType) return Result::ok(base64(value, *mediaType));
  const auto sniffed = sniffBase64(value);
  if (!sniffed) return Result::err(invalid("Media data needs a mediaType because its type cannot be detected"));
  return Result::ok(base64(value, *sniffed));
}

lazycode::Result<Asset, schema::AIError> image(const Input &input, std::optional<std::string> mediaType) {
  auto made = make(input, std::move(mediaType));
  if (!made) return made;
  if (!isImageAsset(*made)) {
    return lazycode::Result<Asset, schema::AIError>::err(invalid("expected an image, got " + made->mediaType));
  }
  return made;
}

}  // namespace lazycode::ai::media

namespace lazycode::schema {

using lazycode::ai::media::Asset;
using lazycode::ai::media::Base64Source;
using lazycode::ai::media::BytesSource;
using lazycode::ai::media::Info;
using lazycode::ai::media::RefSource;
using lazycode::ai::media::Source;
using lazycode::ai::media::UrlSource;

Info Codec<Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Info out;
  out.width = fields.optional<double>("width");
  out.height = fields.optional<double>("height");
  out.durationSeconds = fields.optional<double>("durationSeconds");
  out.sampleRate = fields.optional<double>("sampleRate");
  out.channels = fields.optional<double>("channels");
  out.encoding = fields.optional<std::string>("encoding");
  out.format = fields.optional<std::string>("format");
  return out;
}

Json Codec<Info>::encode(const Info &value) {
  Json out = Json::object();
  put(out, "width", value.width);
  put(out, "height", value.height);
  put(out, "durationSeconds", value.durationSeconds);
  put(out, "sampleRate", value.sampleRate);
  put(out, "channels", value.channels);
  put(out, "encoding", value.encoding);
  put(out, "format", value.format);
  return out;
}

Source Codec<Source>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "bytes") {
    const std::string data = fields.required<std::string>("data");
    const std::string mediaType = fields.required<std::string>("mediaType");
    try {
      return BytesSource{lazycode::util::base64ToBytes(data), mediaType};
    } catch (const std::exception &error) {
      fields.fail("data", error.what());
    }
  }
  if (type == "base64") {
    return Base64Source{fields.required<std::string>("data"), fields.required<std::string>("mediaType")};
  }
  if (type == "url") {
    return UrlSource{fields.required<std::string>("url"), fields.optional<std::string>("mediaType"),
                     fields.optional<double>("expiresAt")};
  }
  if (type == "ref") {
    return RefSource{fields.required<std::string>("provider"), fields.required<std::string>("id"),
                     fields.optional<std::string>("mediaType")};
  }
  fields.fail("type", "expected bytes, base64, url or ref");
}

Json Codec<Source>::encode(const Source &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, BytesSource>) {
          return Json{{"type", "bytes"},
                      {"data", lazycode::util::bytesToBase64(item.data)},
                      {"mediaType", item.mediaType}};
        } else if constexpr (std::is_same_v<T, Base64Source>) {
          return Json{{"type", "base64"}, {"data", item.data}, {"mediaType", item.mediaType}};
        } else if constexpr (std::is_same_v<T, UrlSource>) {
          Json out = Json{{"type", "url"}, {"url", item.url}};
          if (item.mediaType) out["mediaType"] = *item.mediaType;
          if (item.expiresAt) out["expiresAt"] = *item.expiresAt;
          return out;
        } else {
          Json out = Json{{"type", "ref"}, {"provider", item.provider}, {"id", item.id}};
          if (item.mediaType) out["mediaType"] = *item.mediaType;
          return out;
        }
      },
      value);
}

Asset Codec<Asset>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Asset::Input input;
  input.source = fields.required<Source>("source");
  input.info = fields.optional<Info>("info");
  input.native = fields.optional<lazycode::ai::schema::NativeMetadata>("native");
  return Asset(std::move(input));
}

Json Codec<Asset>::encode(const Asset &value) { return value.toJSON(); }

}  // namespace lazycode::schema
