#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "util/result.hpp"

// Embedding requests: one value to embed (text, or a media asset for hosts
// that accept more), the model's options and the normalized request record.
namespace lazycode::ai::embedding {

using Kind = model::Kind;

// One value to embed: text, or a media asset.
using Value = std::variant<std::string, media::Asset>;

// A string is always text; media is an `Asset`, plain bytes, or a data URL,
// URL or base64 string normalized with `media::make`.
using ValueInput = media::Input;

// What the vectors are for, or nullopt for hosts that embed both the same way.
using InputType = std::string;

struct Request : schema::BaseRequest<model::Model> {
  std::vector<Value> values;
  std::optional<double> dimensions;
  std::optional<std::string> inputType;
};

// Input accepted by `request` and `generate`. A built `Request` is also valid
// input.
struct RequestInput : schema::BaseRequest<model::Model> {
  std::vector<ValueInput> values;
  std::optional<double> dimensions;
  std::optional<std::string> inputType;
};

struct Response {
  // One vector per value, in value order.
  std::vector<std::vector<double>> embeddings;
  std::optional<schema::Usage> usage;
  std::optional<schema::NativeMetadata> native;

  bool operator==(const Response &) const = default;
};

// Normalize request input; non-string values become media assets. Throws
// schema::AIError when a media value cannot be normalized.
Request request(const RequestInput &input);

// A built request is valid input too: it comes back unchanged.
Request request(const Request &input);

// Validate a normalized request the way the upstream request schema does.
lazycode::Result<Request, schema::AIError> parse(const Request &input);

}  // namespace lazycode::ai::embedding
