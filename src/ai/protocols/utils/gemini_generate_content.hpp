#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/media_protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"
#include "schema/tool.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// Shared Gemini generateContent request/response helpers: safety settings,
// per-modality token counts, usage and chunk tracking, blocking/finish-reason
// errors, endpoint path/framing, tool media and content media parts.
namespace lazycode::ai::protocols::utils::gemini_generate_content {

using Json = lazycode::schema::Json;

// Provider-defined strings: known values document autocomplete, any string is
// accepted at runtime.
struct SafetySetting {
  std::string category;
  std::string threshold;

  bool operator==(const SafetySetting &) const = default;
};

struct ModalityTokenCount {
  std::string modality;
  std::optional<double> tokenCount;

  bool operator==(const ModalityTokenCount &) const = default;
};

// Gemini's per-modality token counts (`promptTokensDetails`,
// `candidatesTokensDetails`). Malformed arrays decode as absent.
using ModalityTokenCounts = std::vector<ModalityTokenCount>;

// Decode the lenient modality details syntax: absent or malformed is nullopt.
std::optional<ModalityTokenCounts> decodeModalityTokenCounts(const Json &value);

// Decoded `usageMetadata`. Recognized fields use their schema names; unknown
// fields stay in `rest` so they survive into native metadata.
struct UsageMetadata {
  std::optional<double> promptTokenCount;
  std::optional<double> cachedContentTokenCount;
  std::optional<double> toolUsePromptTokenCount;
  std::optional<double> candidatesTokenCount;
  std::optional<double> thoughtsTokenCount;
  std::optional<double> totalTokenCount;
  std::optional<double> cost;
  std::optional<ModalityTokenCounts> promptTokensDetails;
  std::optional<ModalityTokenCounts> candidatesTokensDetails;
  Json rest = Json::object();

  bool operator==(const UsageMetadata &) const = default;
};

// The chunk fields protocol state tracks between frames.
struct Metadata {
  std::optional<UsageMetadata> usage;
  std::optional<std::string> finishReason;
  std::optional<std::string> modelVersion;
  std::optional<std::string> responseId;

  bool operator==(const Metadata &) const = default;
};

// `generateContent` answers with one document shaped exactly like a streamed
// chunk, so both decode through this structure.
template <class Part>
struct Chunk {
  struct Content {
    std::optional<std::vector<Part>> parts;

    bool operator==(const Content &) const = default;
  };
  struct Candidate {
    std::optional<Content> content;
    std::optional<std::string> finishReason;

    bool operator==(const Candidate &) const = default;
  };
  struct PromptFeedback {
    std::optional<std::string> blockReason;
    std::optional<std::string> blockReasonMessage;

    bool operator==(const PromptFeedback &) const = default;
  };

  std::optional<std::vector<Candidate>> candidates;
  std::optional<PromptFeedback> promptFeedback;
  std::optional<UsageMetadata> usageMetadata;
  std::optional<std::string> modelVersion;
  std::optional<std::string> responseId;

  bool operator==(const Chunk &) const = default;
};

// Decode a chunk whose candidate content parts decode as `Part`. Equivalent
// to the upstream `chunk(part)` schema factory for decoding.
template <class Part>
lazycode::Result<Chunk<Part>, lazycode::schema::DecodeError> decodeChunk(const Json &value) {
  using Outcome = lazycode::Result<Chunk<Part>, lazycode::schema::DecodeError>;
  try {
    if (!value.is_object()) lazycode::schema::detail::mismatch("object", value);
    Chunk<Part> out;
    if (const auto it = value.find("candidates"); it != value.end()) {
      if (!it->is_array()) lazycode::schema::detail::mismatch("array", *it);
      std::vector<typename Chunk<Part>::Candidate> candidates;
      candidates.reserve(it->size());
      for (const auto &entry : *it) {
        if (!entry.is_object()) lazycode::schema::detail::mismatch("object", entry);
        typename Chunk<Part>::Candidate candidate;
        if (const auto content = entry.find("content"); content != entry.end()) {
          if (!content->is_object()) lazycode::schema::detail::mismatch("object", *content);
          typename Chunk<Part>::Content decoded;
          if (const auto parts = content->find("parts"); parts != content->end()) {
            if (!parts->is_array()) lazycode::schema::detail::mismatch("array", *parts);
            std::vector<Part> items;
            items.reserve(parts->size());
            for (const auto &part : *parts) items.push_back(lazycode::schema::decodeValue<Part>(part));
            decoded.parts = std::move(items);
          }
          candidate.content = std::move(decoded);
        }
        if (const auto finish = entry.find("finishReason"); finish != entry.end()) {
          candidate.finishReason = lazycode::schema::decodeValue<std::string>(*finish);
        }
        candidates.push_back(std::move(candidate));
      }
      out.candidates = std::move(candidates);
    }
    if (const auto it = value.find("promptFeedback"); it != value.end()) {
      if (!it->is_object()) lazycode::schema::detail::mismatch("object", *it);
      typename Chunk<Part>::PromptFeedback feedback;
      if (const auto reason = it->find("blockReason"); reason != it->end()) {
        feedback.blockReason = lazycode::schema::decodeValue<std::string>(*reason);
      }
      if (const auto message = it->find("blockReasonMessage"); message != it->end()) {
        feedback.blockReasonMessage = lazycode::schema::decodeValue<std::string>(*message);
      }
      out.promptFeedback = std::move(feedback);
    }
    if (const auto it = value.find("usageMetadata"); it != value.end()) {
      out.usageMetadata = lazycode::schema::decodeValue<UsageMetadata>(*it);
    }
    if (const auto it = value.find("modelVersion"); it != value.end()) {
      out.modelVersion = lazycode::schema::decodeValue<std::string>(*it);
    }
    if (const auto it = value.find("responseId"); it != value.end()) {
      out.responseId = lazycode::schema::decodeValue<std::string>(*it);
    }
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(failure.error);
  }
}

// Fold one chunk into the running metadata: a present field replaces the
// previous value, an absent one keeps it.
template <class Part>
Metadata track(Metadata state, const Chunk<Part> &chunk) {
  if (chunk.usageMetadata) state.usage = chunk.usageMetadata;
  if (chunk.candidates && !chunk.candidates->empty() && (*chunk.candidates)[0].finishReason) {
    state.finishReason = (*chunk.candidates)[0].finishReason;
  }
  if (chunk.modelVersion) state.modelVersion = chunk.modelVersion;
  if (chunk.responseId) state.responseId = chunk.responseId;
  return state;
}

namespace detail {

schema::AIError blockedError(const std::string &name, const std::string &blockReason,
                             const std::optional<std::string> &blockReasonMessage, const std::string &frame);
std::optional<schema::AIError> stoppedError(const std::string &name, const std::optional<std::string> &finishReason,
                                            const std::string &frame, const std::string &partial);

}  // namespace detail

// A promptFeedback block reason as a ContentFilter; nullopt when not blocked.
template <class Part>
std::optional<schema::AIError> blocked(const std::string &name, const Chunk<Part> &chunk, const std::string &frame) {
  if (!chunk.promptFeedback || !chunk.promptFeedback->blockReason) return std::nullopt;
  return detail::blockedError(name, *chunk.promptFeedback->blockReason, chunk.promptFeedback->blockReasonMessage,
                              frame);
}

// Finish reasons for which Gemini stops output on safety or policy grounds.
bool contentFiltered(const std::optional<std::string> &finishReason);

// A media answer that stopped before finishing, at a safety or policy filter
// or at the output token limit, even when part of it already arrived.
template <class Part>
std::optional<schema::AIError> stopped(const std::string &name, const Chunk<Part> &chunk, const std::string &frame,
                                       const std::string &partial) {
  std::optional<std::string> finishReason;
  if (chunk.candidates && !chunk.candidates->empty()) finishReason = (*chunk.candidates)[0].finishReason;
  return detail::stoppedError(name, finishReason, frame, partial);
}

// Token usage from `usageMetadata`, including reported cost and per-modality
// meters, with the raw metadata kept under `native.google`.
std::optional<schema::Usage> usage(const std::optional<UsageMetadata> &metadata);

// Image, audio and video token meters from Gemini's per-modality prompt and
// candidate counts.
shared::ModalityUsage modalityUsage(const std::optional<ModalityTokenCounts> &prompt,
                                    const std::optional<ModalityTokenCounts> &candidates);

// Copy the modality token flows onto a schema Usage.
void applyModalityUsage(schema::Usage &usage, const shared::ModalityUsage &modality);

// Native metadata recorded for Gemini responses.
schema::NativeMetadata nativeMetadata(const Metadata &state);

std::string path(const std::string &model, route::media_protocol::Mode mode);

// `generateContent` answers with one document shaped exactly like a streamed
// chunk, so it is a single frame.
route::framing::ByteStream frames(route::framing::ByteStream bytes, route::media_protocol::Mode mode);

// Tool files: video `gs://` references stay Gemini file refs; anything else
// uses the shared tool-file media normalization.
media::Asset toolMedia(const lazycode::schema::tool::FileContent &item);

struct FileData {
  std::string mimeType;
  std::string fileUri;

  bool operator==(const FileData &) const = default;
};
struct InlineData {
  std::string mimeType;
  std::string data;

  bool operator==(const InlineData &) const = default;
};
using MediaPart = std::variant<FileData, InlineData>;

// Video http(s) URLs and Google file refs upload by reference; everything else
// must be inline.
lazycode::Result<MediaPart, schema::AIError> mediaPart(const std::string &route, const media::Asset &asset);

}  // namespace lazycode::ai::protocols::utils::gemini_generate_content

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::protocols::utils::gemini_generate_content::SafetySetting> {
  static lazycode::ai::protocols::utils::gemini_generate_content::SafetySetting decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::gemini_generate_content::SafetySetting &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::gemini_generate_content::ModalityTokenCount> {
  static lazycode::ai::protocols::utils::gemini_generate_content::ModalityTokenCount decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::gemini_generate_content::ModalityTokenCount &value);
};

template <>
struct Codec<lazycode::ai::protocols::utils::gemini_generate_content::UsageMetadata> {
  static lazycode::ai::protocols::utils::gemini_generate_content::UsageMetadata decode(const Json &value);
  static Json encode(const lazycode::ai::protocols::utils::gemini_generate_content::UsageMetadata &value);
};

}  // namespace lazycode::schema
