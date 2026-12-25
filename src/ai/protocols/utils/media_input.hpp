#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Shared media request helpers: inline payload decoding, query parameter
// validation, provider reference matching, OpenAI-shaped image outputs and
// multipart form fields.
namespace lazycode::ai::protocols::utils::media_input {

using Json = lazycode::schema::Json;

// A provider error constructor for malformed output, carrying an optional
// cause defect.
using Invalid = std::function<schema::AIError(const std::string &, std::optional<schema::Defect>)>;

// Owned multipart file bytes; copying mirror's Blob's copied ArrayBuffer.
struct Blob {
  std::vector<uint8_t> data;
  std::string mediaType;

  bool operator==(const Blob &) const = default;
};

// The multipart parts of a form. Text fields and file uploads keep the order
// they were appended in.
struct FormData {
  struct Part {
    std::string name;
    std::variant<std::string, Blob> value;
    std::optional<std::string> filename;

    bool operator==(const Part &) const = default;
  };

  std::vector<Part> parts;

  void append(std::string name, std::string value);
  void append(std::string name, Blob value, std::optional<std::string> filename = std::nullopt);

  bool operator==(const FormData &) const = default;
};

// Owned bytes for multipart uploads; decodes `base64` sources and rejects
// remote sources.
lazycode::Result<std::vector<uint8_t>, schema::AIError> inlineBytes(const std::string &route, const media::Asset &asset);

// A copied Blob with a media type.
Blob blob(const std::vector<uint8_t> &data, std::string mediaType);

using Query = std::map<std::string, route::endpoint::QueryValues>;

// Validates query values: scalars, or arrays of scalars, converted to their
// string form. Absent values are absent from the JSON object.
lazycode::Result<Query, schema::AIError> query(const std::string &route, const Json &values);

// Provider file handle when the ref belongs to this provider; refs from other
// providers are never forwarded.
std::optional<std::string> refID(const media::Asset &asset, const schema::ProviderID &provider);

// Decodes a provider's base64 output once into an owned `bytes` asset,
// sniffing the type when it is not declared.
lazycode::Result<media::Asset, schema::AIError> decodedAsset(const Invalid &invalid, const std::string &label,
                                                           const std::string &data,
                                                           std::optional<std::string> mediaType,
                                                           media::AssetOptions options = {});

struct ImageOutputItem {
  std::optional<std::string> b64_json;
  std::optional<std::string> url;
};

// One image of an OpenAI-shaped `data` array, which carries `b64_json`, a
// `url`, or both. `b64_json` wins; a `data:` URL decodes inline with its own
// media type, and any other URL stays a URL asset for the caller to download.
lazycode::Result<media::Asset, schema::AIError> imageOutput(const Invalid &invalid, const std::string &label,
                                                          const ImageOutputItem &item,
                                                          std::optional<std::string> mediaType,
                                                          media::AssetOptions options = {});

enum class RepeatArrays {
  none,
  brackets,
  plain,
};

struct AppendFieldsOptions {
  std::optional<Json> overlay;
  std::set<std::string> reserved;
  RepeatArrays repeatArrays = RepeatArrays::none;
};

// Appends multipart text fields: strings as-is, other values as JSON, or
// scalar arrays as one part per item with `repeatArrays`, named `key[]` or
// `key`. `overlay` keys in `reserved` are dropped so `http.body` cannot
// replace route-owned fields.
void appendFields(FormData &form, const Json &fields, const AppendFieldsOptions &options);

}  // namespace lazycode::ai::protocols::utils::media_input
