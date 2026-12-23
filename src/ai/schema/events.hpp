#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/schema/finish.hpp"
#include "ai/schema/ids.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::schema {

// Usage in the units the provider reported; `tokens` is a subset of
// inputTokens or outputTokens.
struct ImageMeter {
  std::optional<double> tokens;
  std::optional<double> images;
  std::optional<double> megapixels;

  bool operator==(const ImageMeter &) const = default;
};

struct AudioMeter {
  std::optional<double> tokens;
  std::optional<double> seconds;

  bool operator==(const AudioMeter &) const = default;
};

struct VideoMeter {
  std::optional<double> tokens;
  std::optional<double> seconds;

  bool operator==(const VideoMeter &) const = default;
};

// Token usage: inclusive totals (inputTokens includes cache reads/writes,
// outputTokens includes reasoning) plus a non-overlapping breakdown. Every
// field holds only provider-reported values.
struct Usage {
  struct ImageUse {
    std::optional<ImageMeter> input;
    std::optional<ImageMeter> output;

    bool operator==(const ImageUse &) const = default;
  };
  struct AudioUse {
    std::optional<AudioMeter> input;
    std::optional<AudioMeter> output;

    bool operator==(const AudioUse &) const = default;
  };
  struct VideoUse {
    std::optional<VideoMeter> input;
    std::optional<VideoMeter> output;

    bool operator==(const VideoUse &) const = default;
  };
  struct Experimental {
    std::optional<double> inputCharacters;
    std::optional<double> planCredits;

    bool operator==(const Experimental &) const = default;
  };
  struct Cost {
    enum class Source { provider, estimate };
    double usd = 0;
    Source source = Source::estimate;

    bool operator==(const Cost &) const = default;
  };

  // Effective input size of the final message iteration, when reported.
  std::optional<double> contextTokens;
  std::optional<double> inputTokens;
  std::optional<double> outputTokens;
  std::optional<double> nonCachedInputTokens;
  std::optional<double> cacheReadInputTokens;
  std::optional<double> cacheWriteInputTokens;
  std::optional<double> reasoningTokens;
  std::optional<double> totalTokens;
  std::optional<double> webSearches;
  std::optional<ImageUse> image;
  std::optional<AudioUse> audio;
  std::optional<VideoUse> video;
  std::optional<Experimental> experimental;
  std::optional<Cost> cost;
  std::optional<NativeMetadata> native;

  // Non-reasoning output tokens (including compaction summaries), clamped to
  // zero.
  static double visibleOutputTokens(const Usage &usage);

  bool operator==(const Usage &) const = default;
};

// A replacement context window, not an assistant message to append.
struct CompactionResponse {
  std::vector<Message> replacement;
  std::optional<Usage> usage;
};

// A checkpoint only; retained history and replacement-window construction
// belong to the caller.
struct CompactionCheckpointResponse {
  EncryptedCompactionPart checkpoint;
  std::string responseID;
  std::optional<Usage> usage;
};

struct StepStart {
  double index = 0;

  bool operator==(const StepStart &) const = default;
};

struct TextStart {
  ContentBlockID id;
  std::optional<NativeMetadata> native;

  bool operator==(const TextStart &) const = default;
};

struct TextDelta {
  ContentBlockID id;
  std::string text;
  std::optional<NativeMetadata> native;

  bool operator==(const TextDelta &) const = default;
};

struct TextEnd {
  ContentBlockID id;
  // Authoritative complete value; replaces accumulated deltas when present.
  std::optional<std::string> text;
  std::optional<NativeMetadata> native;

  bool operator==(const TextEnd &) const = default;
};

struct ReasoningStart {
  ContentBlockID id;
  std::optional<NativeMetadata> native;

  bool operator==(const ReasoningStart &) const = default;
};

struct ReasoningDelta {
  ContentBlockID id;
  std::string text;
  std::optional<NativeMetadata> native;

  bool operator==(const ReasoningDelta &) const = default;
};

struct ReasoningEnd {
  ContentBlockID id;
  std::optional<std::string> text;
  std::optional<NativeMetadata> native;

  bool operator==(const ReasoningEnd &) const = default;
};

struct ToolInputStart {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  std::optional<bool> providerExecuted;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolInputStart &) const = default;
};

struct ToolInputDelta {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  std::string text;
  // Best-effort parse of all input fragments received through this delta.
  std::optional<Json> input;

  bool operator==(const ToolInputDelta &) const = default;
};

struct ToolInputEnd {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolInputEnd &) const = default;
};

// A local tool call whose final input could not be decoded.
struct ToolInputError {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  std::string raw;

  bool operator==(const ToolInputError &) const = default;
};

struct ToolCall {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  Json input;
  std::optional<bool> providerExecuted;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolCall &) const = default;
};

struct ToolResult {
  ToolCallID id;
  std::string name;
  std::optional<std::string> nameSpace;
  ToolResultValue result;
  std::optional<bool> providerExecuted;
  std::optional<NativeMetadata> native;

  bool operator==(const ToolResult &) const = default;
};

struct StepFinish : FinishDetails {
  double index = 0;
  std::optional<Usage> usage;
  std::optional<NativeMetadata> native;

  bool operator==(const StepFinish &) const = default;
};

struct Finish : FinishDetails {
  std::optional<Usage> usage;
  // The final assistant message, set by ai.stream and ai.loop.
  std::optional<AssistantMessage> message;
  std::optional<NativeMetadata> native;

  bool operator==(const Finish &) const = default;
};

// A generated media asset emitted as first-class output.
struct MediaEvent {
  media::Asset media;
  std::optional<NativeMetadata> native;

  bool operator==(const MediaEvent &) const = default;
};

// One provider frame as received, emitted before the events parsed from it
// when the request sets includeRaw.
struct RawEvent {
  Json data;

  bool operator==(const RawEvent &) const = default;
};

using StreamEvent =
    std::variant<CompactionPart, StepStart, TextStart, TextDelta, TextEnd, ReasoningStart, ReasoningDelta,
                 ReasoningEnd, ToolInputStart, ToolInputDelta, ToolInputEnd, ToolInputError, ToolCall,
                 ToolResult, MediaEvent, StepFinish, Finish, RawEvent>;

// The `type` discriminator of a stream event.
std::string_view tag(const StreamEvent &event);

// Constructors mirroring StreamEvent's static helpers. Branded IDs are plain
// strings in the port, so the ID-taking overloads are the struct constructors.
namespace stream_event {

StreamEvent compaction(const CompactionPart &part);
StreamEvent stepStart(StepStart event);
StreamEvent textStart(TextStart event);
StreamEvent textDelta(TextDelta event);
StreamEvent textEnd(TextEnd event);
StreamEvent reasoningStart(ReasoningStart event);
StreamEvent reasoningDelta(ReasoningDelta event);
StreamEvent reasoningEnd(ReasoningEnd event);
StreamEvent toolInputStart(ToolInputStart event);
StreamEvent toolInputDelta(ToolInputDelta event);
StreamEvent toolInputEnd(ToolInputEnd event);
StreamEvent toolInputError(ToolInputError event);
StreamEvent toolCall(ToolCall event);
// A tool call whose input arrived as JSON text: a tool-call with the parsed
// input (empty text is {}), or a tool-input-error carrying the text.
StreamEvent toolCallText(ToolCall event);
StreamEvent toolResult(ToolResult event);
StreamEvent media(MediaEvent event);
StreamEvent stepFinish(StepFinish event);
StreamEvent finish(Finish event);
StreamEvent raw(RawEvent event);

}  // namespace stream_event

// The result of one model call: its assistant message, usage and why it
// stopped.
struct TextResponse {
  AssistantMessage message;
  std::optional<Usage> usage;
  FinishDetails finish;
};

// A text or reasoning block being assembled.
struct ContentSlot {
  // "text" or "reasoning"
  std::string kind;
  std::vector<std::string> chunks;
  std::optional<std::string> text;
  std::optional<NativeMetadata> native;
};

struct ResponseState {
  std::vector<ToolInputError> invalid;
  bool output = false;
  std::optional<Usage> usage;
  std::optional<FinishDetails> finish;
  std::vector<std::variant<AssistantPart, std::shared_ptr<ContentSlot>>> parts;
  std::map<std::string, std::shared_ptr<ContentSlot>> textSlots;
  std::map<std::string, std::shared_ptr<ContentSlot>> reasoningSlots;

  AssistantMessage message() const;
};

// Internal fold that assembles one provider attempt. A state has a single
// owner: reduce mutates it in place, so earlier states must not be reused.
namespace ResponseFold {

using State = ResponseState;

// The finish details of a `finish` or `step-finish` event, without the event's
// other fields.
FinishDetails finish(const FinishDetails &event);
// Initial empty fold state.
State empty();
// Fold one provider-neutral event into the state.
State &reduce(State &state, const StreamEvent &event);
// Return the completed response only after the terminal finish.
std::optional<TextResponse> complete(const State &state);
// The TextResponse for a call, as generate returns it.
TextResponse result(AssistantMessage message, std::optional<Usage> usage, FinishDetails finish);
// Output that arrived before a failure, or nullopt if only step-start did.
std::optional<PartialResponse> partial(const State &state);
// The serializable part of a response for AIError.partial: its answer text.
PartialResponse partialOf(const AssistantMessage &message);

}  // namespace ResponseFold

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::Usage> {
  static lazycode::ai::schema::Usage decode(const Json &value);
  static Json encode(const lazycode::ai::schema::Usage &value);
};

template <>
struct Codec<lazycode::ai::schema::StreamEvent> {
  static lazycode::ai::schema::StreamEvent decode(const Json &value);
  static Json encode(const lazycode::ai::schema::StreamEvent &value);
};

}  // namespace lazycode::schema
