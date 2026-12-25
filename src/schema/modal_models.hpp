#pragma once

#include <asio.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "platform/http_client.hpp"
#include "schema/codec.hpp"
#include "schema/model.hpp"
#include "util/result.hpp"

namespace lazycode::schema::modal_models {

inline constexpr std::string_view PROVIDER_ID = "modal";

// A price value as returned by the Modal proxy: a decimal string or a number.
using Price = std::variant<std::string, double>;

struct Pricing {
  std::optional<Price> prompt;
  std::optional<Price> completion;
  std::optional<Price> input_cache_read;

  bool operator==(const Pricing &) const = default;
};

struct ReasoningOption {
  std::string type;
  std::vector<std::optional<std::string>> values;

  bool operator==(const ReasoningOption &) const = default;
};

// Remote `interleaved` is either a boolean or the reasoning field name from an
// object `{ field: "reasoning" | "reasoning_content" | "reasoning_details" }`.
using Interleaved = std::variant<bool, std::string>;

struct RemoteModel {
  std::string id;
  std::optional<std::string> base_model_id;
  std::optional<std::string> hugging_face_id;
  std::optional<std::string> name;
  std::optional<std::vector<std::string>> input_modalities;
  std::optional<std::vector<std::string>> output_modalities;
  std::optional<double> context_length;
  std::optional<double> max_output_length;
  std::optional<Pricing> pricing;
  std::optional<std::vector<std::string>> supported_sampling_parameters;
  std::optional<std::vector<std::string>> supported_features;
  std::optional<std::vector<ReasoningOption>> reasoning_options;
  std::optional<Interleaved> interleaved;

  bool operator==(const RemoteModel &) const = default;
};

using Snapshot = std::vector<RemoteModel>;

// Tolerant per-entry decode: a malformed entry yields nullopt so one bad model
// cannot discard the whole inventory.
std::optional<RemoteModel> decodeModel(const Json &raw);

// Strict envelope (`Schema.Struct({ data: Schema.Array(Schema.Unknown) })`)
// followed by tolerant per-entry decoding. Throws DecodeFailure when the
// envelope is malformed.
Snapshot decodeSnapshot(const Json &body);

// Combines remote facts with source templates (matched by base_model_id,
// hugging_face_id, then id), never a previously transformed result.
std::map<model::ID, model::Info> derive(const std::string &baseURL, const Snapshot &remote,
                                        const std::vector<model::Info> &existing);

// GET `<baseURL>/models` with Bearer auth, 2xx check, 3 second timeout, JSON
// envelope decode. Failures carry the transport/status/decode message.
asio::awaitable<Result<Snapshot, std::string>> load(platform::HttpClient http, std::string baseURL,
                                                    std::string apiKey);

// Load and derive in one step.
asio::awaitable<Result<std::map<model::ID, model::Info>, std::string>> get(
    platform::HttpClient http, std::string baseURL, std::string apiKey, std::vector<model::Info> existing);

}  // namespace lazycode::schema::modal_models
