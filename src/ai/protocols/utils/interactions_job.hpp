#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/shared.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"

// Shared Google Interactions job helpers: interaction document schemas,
// status/failure tables, canonical error codes, usage mapping and model output
// extraction.
namespace lazycode::ai::protocols::utils::interactions_job {

using Json = lazycode::schema::Json;

struct Content {
  std::string type;
  std::optional<std::string> data;
  std::optional<std::string> uri;
  std::optional<std::string> mime_type;
  std::optional<std::string> text;

  bool operator==(const Content &) const = default;
};

struct ModalityToken {
  std::string modality;
  std::optional<double> tokens;

  bool operator==(const ModalityToken &) const = default;
};

using ModalityTokens = std::vector<ModalityToken>;

// Decode the lenient modality token array: absent or malformed is nullopt.
std::optional<ModalityTokens> decodeModalityTokens(const Json &value);

// Native usage fields plus any unknown keys preserved in `rest`.
struct NativeUsage {
  std::optional<double> total_input_tokens;
  std::optional<double> total_output_tokens;
  std::optional<double> total_thought_tokens;
  std::optional<double> total_cached_tokens;
  std::optional<double> total_tokens;
  std::optional<ModalityTokens> input_tokens_by_modality;
  std::optional<ModalityTokens> output_tokens_by_modality;
  Json rest = Json::object();

  bool operator==(const NativeUsage &) const = default;
};

struct Step {
  std::string type;
  std::optional<std::vector<Content>> content;

  bool operator==(const Step &) const = default;
};

struct InteractionError {
  std::optional<std::string> code;
  std::optional<std::string> message;

  bool operator==(const InteractionError &) const = default;
};

struct Interaction {
  std::string id;
  std::string status;
  std::optional<std::string> model;
  std::optional<std::vector<Step>> steps;
  std::optional<NativeUsage> usage;
  std::optional<std::vector<InteractionError>> errors;

  bool operator==(const Interaction &) const = default;
};

// Provider job state table: queued/in_progress/requires_continuation stay
// running; requires_action/completed/incomplete/idle/budget_exceeded complete;
// failed/cancelled terminate. Unknown states have no entry.
const std::map<std::string, std::string> &statusTable();
std::optional<std::string> status(const std::string &native);

// Interaction failure codes mapped to package failure names.
const std::map<std::string, std::string> &failureTable();
// A missing or unmapped code is a generic Provider failure.
std::string failure(const std::optional<std::string> &code);

// Last URI segment, trimmed, uppercased with hyphens as underscores; an empty
// result is nullopt.
std::optional<std::string> errorCode(const std::optional<std::string> &code);

// Content filtering appears either as Interactions' own CONTENT_BLOCKED code
// or as one of Gemini's filter reasons.
bool blocked(const std::vector<std::string> &codes);

struct Reported {
  std::vector<std::string> codes;
  std::vector<std::string> messages;

  bool operator==(const Reported &) const = default;
};

// Error codes and trimmed non-empty messages from an interaction document.
Reported reported(const Interaction &interaction);

// `total_output_tokens` leaves out thinking, so outputTokens adds it back to
// match Usage's inclusive contract. The raw usage is kept under `key` in
// native metadata.
schema::Usage toUsage(const NativeUsage &usage, const std::string &key);

// Concatenated content of every `model_output` step.
std::vector<Content> modelOutputs(const Interaction &interaction);

// Path helpers from the queued route definition: job items live under
// `path/<encoded token>` and cancellation posts to `<item>/cancel`.
std::string itemPath(const std::string &path, const std::string &token);
std::string cancelPath(const std::string &path, const std::string &token);

}  // namespace lazycode::ai::protocols::utils::interactions_job

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::Content> {
  static lazycode::ai::protocols::utils::interactions_job::Content decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::Content &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::ModalityTokens> {
  static lazycode::ai::protocols::utils::interactions_job::ModalityTokens decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::ModalityTokens &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::NativeUsage> {
  static lazycode::ai::protocols::utils::interactions_job::NativeUsage decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::NativeUsage &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::Step> {
  static lazycode::ai::protocols::utils::interactions_job::Step decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::Step &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::InteractionError> {
  static lazycode::ai::protocols::utils::interactions_job::InteractionError decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::InteractionError &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::interactions_job::Interaction> {
  static lazycode::ai::protocols::utils::interactions_job::Interaction decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::interactions_job::Interaction &value);
};

}  // namespace lazycode::schema
