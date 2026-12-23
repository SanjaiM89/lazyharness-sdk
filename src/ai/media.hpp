#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ai/media_state.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/ids.hpp"
#include "ai/schema/options.hpp"
#include "ai/utils/media_type.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::media {

using Json = lazycode::schema::Json;
// Re-exported like upstream media.ts.
using utils::media_type::detectMediaType;

// The serializable wire/persistence form of a media asset.
struct BytesSource {
  std::vector<uint8_t> data;
  std::string mediaType;

  bool operator==(const BytesSource &) const = default;
};
struct Base64Source {
  std::string data;
  std::string mediaType;

  bool operator==(const Base64Source &) const = default;
};
struct UrlSource {
  std::string url;
  std::optional<std::string> mediaType;
  // Epoch milliseconds after which the provider no longer serves the URL.
  std::optional<double> expiresAt;

  bool operator==(const UrlSource &) const = default;
};
// A provider-side handle: OpenAI file_id, Gemini file URI, gs://, or a prior
// generation id.
struct RefSource {
  schema::ProviderID provider;
  std::string id;
  std::optional<std::string> mediaType;

  bool operator==(const RefSource &) const = default;
};

using Source = std::variant<BytesSource, Base64Source, UrlSource, RefSource>;

// The `type` discriminator of a source.
std::string_view tag(const Source &source);
std::optional<std::string> mediaTypeOf(const Source &source);

// `${number}:${number}`.
using AspectRatio = std::string;
bool isValidAspectRatio(std::string_view value);

enum class Kind { image, video, audio, document, other };
std::string_view toString(Kind value);
std::optional<Kind> kindFromString(std::string_view value);
Kind kindOf(std::string_view mediaType);

// Container-independent facts about the payload.
struct Info {
  std::optional<double> width;
  std::optional<double> height;
  std::optional<double> durationSeconds;
  std::optional<double> sampleRate;
  std::optional<double> channels;
  std::optional<std::string> encoding;
  std::optional<std::string> format;

  bool operator==(const Info &) const = default;
};

// Synchronous view of an inline payload.
struct Inline {
  std::string mediaType;
  std::string base64;
  std::string dataUrl;

  bool operator==(const Inline &) const = default;
};

// Media as plain data: a serializable source and caller metadata.
class Asset {
 public:
  struct Input {
    Source source;
    std::optional<Info> info;
    std::optional<schema::NativeMetadata> native;
    // Headers required to download a `url` source; runtime-only, never part
    // of the source or the JSON codec.
    std::optional<std::map<std::string, std::string>> headers;
  };

  explicit Asset(Input input);

  [[nodiscard]] Kind kind() const { return kindOf(mediaType); }
  // Epoch milliseconds after which a `url` source stops resolving.
  [[nodiscard]] std::optional<double> expiresAt() const;
  // Inline payload without effects; nullopt for `url` and `ref` sources.
  [[nodiscard]] std::optional<Inline> inline_() const;
  // The AssetEncoded JSON form with `bytes` sources as base64.
  [[nodiscard]] Json toJSON() const;
  [[nodiscard]] media_state::AssetState &state() const;

  // Plain-data equality: the runtime state handle is not part of the value.
  bool operator==(const Asset &other) const {
    return source == other.source && mediaType == other.mediaType && info == other.info && native == other.native;
  }

  Source source;
  // Derived from the source: declared type, sniffed magic bytes, then
  // application/octet-stream.
  std::string mediaType;
  std::optional<Info> info;
  std::optional<schema::NativeMetadata> native;

 private:
  media_state::Handle state_;
};

// Everything an asset constructor takes except the source.
struct AssetOptions {
  std::optional<Info> info;
  std::optional<schema::NativeMetadata> native;
  std::optional<std::map<std::string, std::string>> headers;
};

inline constexpr std::string_view OCTET_STREAM = "application/octet-stream";

Asset from(Source source, AssetOptions options = {});
Asset bytes(const std::vector<uint8_t> &data, std::optional<std::string> mediaType = std::nullopt,
            AssetOptions options = {});
Asset base64(const std::string &data, const std::string &mediaType, AssetOptions options = {});
Asset url(const std::string &value, std::optional<std::string> mediaType = std::nullopt,
          std::optional<double> expiresAt = std::nullopt, AssetOptions options = {});
Asset ref(const schema::ProviderID &provider, const std::string &id, std::optional<std::string> mediaType = std::nullopt,
          AssetOptions options = {});

// Parse a data:<mime>;base64,<data> URL, or nullopt when the value is not a
// base64 data URL.
std::optional<Asset> parseDataUrl(const std::string &value, AssetOptions options = {});

// Like parseDataUrl, but a malformed value is an error.
lazycode::Result<Asset, schema::AIError> fromDataUrl(const std::string &dataUrl, AssetOptions options = {});

// The asset a tool-result file names: `uri` holds a data URL, a URL or bare
// base64, and the declared `mime` wins over a data URL's own type.
Asset fromToolFile(const std::string &uri, const std::string &mime);

// What file inputs accept: an Asset, bytes, or a string holding a data URL,
// an http(s) URL or base64.
using Input = std::variant<Asset, std::vector<uint8_t>, std::string>;

bool isImageAsset(const Asset &asset);

// Normalize file input into an Asset.
lazycode::Result<Asset, schema::AIError> make(const Input &input, std::optional<std::string> mediaType = std::nullopt);

// Normalize input into an image asset; an asset known not to be an image is
// an error.
lazycode::Result<Asset, schema::AIError> image(const Input &input, std::optional<std::string> mediaType = std::nullopt);

}  // namespace lazycode::ai::media

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::media::Info> {
  static lazycode::ai::media::Info decode(const Json &value);
  static Json encode(const lazycode::ai::media::Info &value);
};

template <>
struct Codec<lazycode::ai::media::Source> {
  static lazycode::ai::media::Source decode(const Json &value);
  static Json encode(const lazycode::ai::media::Source &value);
};

// Asset in the type domain and AssetEncoded on the wire.
template <>
struct Codec<lazycode::ai::media::Asset> {
  static lazycode::ai::media::Asset decode(const Json &value);
  static Json encode(const lazycode::ai::media::Asset &value);
};

}  // namespace lazycode::schema
