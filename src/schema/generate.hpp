#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/blob_store.hpp"
#include "schema/codec.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"

namespace lazycode::schema::generate {

struct File {
  std::string data;
  std::string mime;
  std::optional<std::string> name;

  bool operator==(const File &) const = default;
};

struct ImageFile {
  std::string data;
  std::string mime;
  std::optional<std::string> name;

  bool operator==(const ImageFile &) const = default;
};

struct Usage {
  std::optional<double> input;
  std::optional<double> output;

  bool operator==(const Usage &) const = default;
};

using Native = std::map<std::string, Json>;

// `${number}:${number}` with no signs or exponents.
using ImageAspect = std::string;
bool isValidImageAspect(std::string_view value);

// Open-ended size tier such as "1K".
using ImageResolution = std::string;

struct ImageRequest {
  model::Ref model;
  std::string prompt;
  std::optional<std::vector<File>> images;
  std::optional<int64_t> n;
  std::optional<ImageAspect> aspect;
  std::optional<ImageResolution> resolution;

  bool operator==(const ImageRequest &) const = default;
};

struct ImageOutput {
  std::string data;
  std::string mime;
  std::optional<std::string> name;

  bool operator==(const ImageOutput &) const = default;
};

struct ImageResult {
  std::vector<ImageOutput> images;
  std::optional<money::USD> cost;
  std::optional<Usage> tokens;
  std::optional<Native> native;
  std::optional<std::vector<std::string>> warnings;

  bool operator==(const ImageResult &) const = default;
};

// Strict, because the server names files after it:
// video_ + 12 lowercase hex + 14 base62 characters.
using VideoID = std::string;
bool isValidVideoID(std::string_view value);
VideoID createVideoID();

// An ImageAspect, or "auto" to follow the start image.
using VideoAspect = std::string;
bool isValidVideoAspect(std::string_view value);

// Open-ended size tier such as "480p".
using VideoResolution = std::string;

struct VideoRequest {
  model::Ref model;
  std::string prompt;
  std::optional<ImageFile> start;
  std::optional<ImageFile> end;
  std::optional<std::vector<File>> references;
  std::optional<int64_t> duration;
  std::optional<VideoAspect> aspect;
  std::optional<VideoResolution> resolution;
  std::optional<bool> sound;

  bool operator==(const VideoRequest &) const = default;
};

enum class VideoErrorReason { failed, cancelled, expired, unknown };
std::string_view toString(VideoErrorReason value);

struct VideoRunning {
  VideoID id;

  bool operator==(const VideoRunning &) const = default;
};

struct VideoCompleted {
  VideoID id;
  std::vector<blob_store::Info> blobs;

  bool operator==(const VideoCompleted &) const = default;
};

struct VideoError {
  VideoID id;
  std::string error;
  VideoErrorReason reason = VideoErrorReason::unknown;

  bool operator==(const VideoError &) const = default;
};

using VideoJob = std::variant<VideoRunning, VideoCompleted, VideoError>;

struct TranscriptionRequest {
  model::Ref model;
  File audio;
  std::optional<std::vector<ImageFile>> images;
  std::optional<std::string> language;
  std::optional<std::string> prompt;
  std::optional<std::string> timestamps;

  bool operator==(const TranscriptionRequest &) const = default;
};

struct TranscriptionTiming {
  std::string text;
  double startSeconds = 0;
  double endSeconds = 0;

  bool operator==(const TranscriptionTiming &) const = default;
};

struct TranscriptionResult {
  std::string text;
  std::optional<std::string> language;
  std::optional<double> duration;
  std::optional<std::vector<TranscriptionTiming>> segments;
  std::optional<std::vector<TranscriptionTiming>> words;
  std::optional<money::USD> cost;
  std::optional<Usage> tokens;
  std::optional<Native> native;

  bool operator==(const TranscriptionResult &) const = default;
};

struct SpeechRequest {
  model::Ref model;
  std::string text;
  std::optional<std::string> voice;
  std::optional<std::string> format;
  std::optional<double> speed;
  std::optional<std::string> language;
  std::optional<std::string> instructions;

  bool operator==(const SpeechRequest &) const = default;
};

struct DecisionTextPart {
  std::string text;

  bool operator==(const DecisionTextPart &) const = default;
};

struct DecisionJsonPart {
  Json value;

  bool operator==(const DecisionJsonPart &) const = default;
};

struct DecisionFilePart {
  File file;

  bool operator==(const DecisionFilePart &) const = default;
};

using DecisionPart = std::variant<DecisionTextPart, DecisionJsonPart, DecisionFilePart>;

// Typed choice values: true and "true" are different values.
using ChoiceValue = std::variant<std::string, bool>;

struct PredicateCriteria {
  std::optional<std::string> true_;
  std::optional<std::string> false_;

  bool operator==(const PredicateCriteria &) const = default;
};

struct PredicateQuestion {
  std::string name;
  std::string instructions;
  std::optional<PredicateCriteria> criteria;

  bool operator==(const PredicateQuestion &) const = default;
};

struct ChoiceOption {
  ChoiceValue value;
  std::optional<std::string> description;

  bool operator==(const ChoiceOption &) const = default;
};

struct ChoiceQuestion {
  std::string name;
  std::string instructions;
  std::vector<ChoiceOption> choices;

  bool operator==(const ChoiceQuestion &) const = default;
};

struct ScoreLevel {
  std::string label;
  std::optional<std::string> description;

  bool operator==(const ScoreLevel &) const = default;
};

struct ScoreQuestion {
  std::string name;
  std::string instructions;
  std::vector<ScoreLevel> levels;

  bool operator==(const ScoreQuestion &) const = default;
};

using DecisionQuestion = std::variant<PredicateQuestion, ChoiceQuestion, ScoreQuestion>;

struct DecisionRequest {
  model::Ref model;
  std::vector<DecisionPart> input;
  std::vector<DecisionQuestion> questions;

  bool operator==(const DecisionRequest &) const = default;
};

struct PredicateAnswer {
  std::string name;
  double probability = 0;

  bool operator==(const PredicateAnswer &) const = default;
};

struct ChoiceProbability {
  ChoiceValue value;
  double probability = 0;

  bool operator==(const ChoiceProbability &) const = default;
};

struct ChoiceAnswer {
  std::string name;
  ChoiceValue choice;
  std::vector<ChoiceProbability> probabilities;
  double confidence = 0;

  bool operator==(const ChoiceAnswer &) const = default;
};

struct ScoreProbability {
  int64_t value = 0;
  std::string label;
  double probability = 0;

  bool operator==(const ScoreProbability &) const = default;
};

struct ScoreAnswer {
  std::string name;
  double score = 0;
  std::vector<ScoreProbability> probabilities;
  double confidence = 0;

  bool operator==(const ScoreAnswer &) const = default;
};

struct ErrorAnswer {
  std::string name;
  std::string reason;
  std::optional<std::string> message;

  bool operator==(const ErrorAnswer &) const = default;
};

using DecisionAnswer = std::variant<PredicateAnswer, ChoiceAnswer, ScoreAnswer, ErrorAnswer>;

struct DecisionResult {
  std::vector<DecisionAnswer> answers;
  std::optional<money::USD> cost;
  std::optional<Usage> tokens;
  std::optional<Native> native;

  bool operator==(const DecisionResult &) const = default;
};

}  // namespace lazycode::schema::generate

namespace lazycode::schema {

template <>
struct Codec<generate::File> {
  static generate::File decode(const Json &value);
  static Json encode(const generate::File &value);
};

template <>
struct Codec<generate::ImageFile> {
  static generate::ImageFile decode(const Json &value);
  static Json encode(const generate::ImageFile &value);
};

template <>
struct Codec<generate::Usage> {
  static generate::Usage decode(const Json &value);
  static Json encode(const generate::Usage &value);
};

template <>
struct Codec<generate::ImageRequest> {
  static generate::ImageRequest decode(const Json &value);
  static Json encode(const generate::ImageRequest &value);
};

template <>
struct Codec<generate::ImageOutput> {
  static generate::ImageOutput decode(const Json &value);
  static Json encode(const generate::ImageOutput &value);
};

template <>
struct Codec<generate::ImageResult> {
  static generate::ImageResult decode(const Json &value);
  static Json encode(const generate::ImageResult &value);
};

template <>
struct Codec<generate::VideoRequest> {
  static generate::VideoRequest decode(const Json &value);
  static Json encode(const generate::VideoRequest &value);
};

template <>
struct Codec<generate::VideoErrorReason> {
  static generate::VideoErrorReason decode(const Json &value);
  static Json encode(generate::VideoErrorReason value);
};

template <>
struct Codec<generate::VideoJob> {
  static generate::VideoJob decode(const Json &value);
  static Json encode(const generate::VideoJob &value);
};

template <>
struct Codec<generate::TranscriptionRequest> {
  static generate::TranscriptionRequest decode(const Json &value);
  static Json encode(const generate::TranscriptionRequest &value);
};

template <>
struct Codec<generate::TranscriptionTiming> {
  static generate::TranscriptionTiming decode(const Json &value);
  static Json encode(const generate::TranscriptionTiming &value);
};

template <>
struct Codec<generate::TranscriptionResult> {
  static generate::TranscriptionResult decode(const Json &value);
  static Json encode(const generate::TranscriptionResult &value);
};

template <>
struct Codec<generate::SpeechRequest> {
  static generate::SpeechRequest decode(const Json &value);
  static Json encode(const generate::SpeechRequest &value);
};

template <>
struct Codec<generate::DecisionPart> {
  static generate::DecisionPart decode(const Json &value);
  static Json encode(const generate::DecisionPart &value);
};

template <>
struct Codec<generate::DecisionQuestion> {
  static generate::DecisionQuestion decode(const Json &value);
  static Json encode(const generate::DecisionQuestion &value);
};

template <>
struct Codec<generate::DecisionRequest> {
  static generate::DecisionRequest decode(const Json &value);
  static Json encode(const generate::DecisionRequest &value);
};

template <>
struct Codec<generate::DecisionAnswer> {
  static generate::DecisionAnswer decode(const Json &value);
  static Json encode(const generate::DecisionAnswer &value);
};

template <>
struct Codec<generate::ChoiceOption> {
  static generate::ChoiceOption decode(const Json &value);
  static Json encode(const generate::ChoiceOption &value);
};

template <>
struct Codec<generate::ScoreLevel> {
  static generate::ScoreLevel decode(const Json &value);
  static Json encode(const generate::ScoreLevel &value);
};

template <>
struct Codec<generate::ChoiceProbability> {
  static generate::ChoiceProbability decode(const Json &value);
  static Json encode(const generate::ChoiceProbability &value);
};

template <>
struct Codec<generate::ScoreProbability> {
  static generate::ScoreProbability decode(const Json &value);
  static Json encode(const generate::ScoreProbability &value);
};

template <>
struct Codec<generate::DecisionResult> {
  static generate::DecisionResult decode(const Json &value);
  static Json encode(const generate::DecisionResult &value);
};

}  // namespace lazycode::schema
