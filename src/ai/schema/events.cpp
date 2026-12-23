#include "ai/schema/events.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>

#include "ai/utils/json.hpp"

namespace lazycode::ai::schema {

double Usage::visibleOutputTokens(const Usage &usage) {
  return std::max(0.0, usage.outputTokens.value_or(0) - usage.reasoningTokens.value_or(0));
}

namespace {

std::string slotTextValue(const ContentSlot &slot) {
  if (slot.text) return *slot.text;
  std::string joined;
  for (const auto &chunk : slot.chunks) joined += chunk;
  return joined;
}

AssistantPart slotPart(const ContentSlot &slot) {
  if (slot.kind == "text") return TextPart{slotTextValue(slot), std::nullopt, slot.native};
  return ReasoningPart{slotTextValue(slot), std::nullopt, std::nullopt, slot.native};
}

std::shared_ptr<ContentSlot> ensureSlot(ResponseState &state, const std::string &kind, const std::string &id,
                                       const std::optional<NativeMetadata> &native) {
  auto &slots = kind == "text" ? state.textSlots : state.reasoningSlots;
  const auto found = slots.find(id);
  if (found != slots.end()) return found->second;
  auto slot = std::make_shared<ContentSlot>(ContentSlot{kind, {}, std::string(""), native});
  state.parts.push_back(slot);
  slots[id] = slot;
  return slot;
}

void reduceContentDelta(ResponseState &state, const std::string &kind, const std::string &id,
                        const std::string &text, const std::optional<NativeMetadata> &native) {
  const auto slot = ensureSlot(state, kind, id, native);
  if (!text.empty()) {
    if (slot->text) {
      if (!slot->text->empty()) slot->chunks.push_back(*slot->text);
      slot->text = std::nullopt;
    }
    slot->chunks.push_back(text);
  }
  if (native) slot->native = native;
}

void reduceContentEnd(ResponseState &state, const std::string &kind, const std::string &id,
                      const std::optional<std::string> &text, const std::optional<NativeMetadata> &native) {
  std::shared_ptr<ContentSlot> slot;
  if (!text) {
    auto &slots = kind == "text" ? state.textSlots : state.reasoningSlots;
    const auto found = slots.find(id);
    if (found == slots.end()) return;
    slot = found->second;
  } else {
    slot = ensureSlot(state, kind, id, native);
  }
  if (text) {
    slot->chunks.clear();
    slot->text = text;
  }
  if (native) slot->native = native;
}

FinishDetails finishDetails(const FinishDetails &event) {
  return FinishDetails{event.reason, event.detail, event.raw};
}

}  // namespace

AssistantMessage ResponseState::message() const {
  AssistantMessage out;
  for (const auto &entry : parts) {
    if (const auto *part = std::get_if<AssistantPart>(&entry)) {
      out.content.push_back(*part);
    } else {
      out.content.push_back(slotPart(*std::get<std::shared_ptr<ContentSlot>>(entry)));
    }
  }
  return out;
}

std::string_view tag(const StreamEvent &event) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, CompactionPart>) return "compaction";
        else if constexpr (std::is_same_v<T, StepStart>) return "step-start";
        else if constexpr (std::is_same_v<T, TextStart>) return "text-start";
        else if constexpr (std::is_same_v<T, TextDelta>) return "text-delta";
        else if constexpr (std::is_same_v<T, TextEnd>) return "text-end";
        else if constexpr (std::is_same_v<T, ReasoningStart>) return "reasoning-start";
        else if constexpr (std::is_same_v<T, ReasoningDelta>) return "reasoning-delta";
        else if constexpr (std::is_same_v<T, ReasoningEnd>) return "reasoning-end";
        else if constexpr (std::is_same_v<T, ToolInputStart>) return "tool-input-start";
        else if constexpr (std::is_same_v<T, ToolInputDelta>) return "tool-input-delta";
        else if constexpr (std::is_same_v<T, ToolInputEnd>) return "tool-input-end";
        else if constexpr (std::is_same_v<T, ToolInputError>) return "tool-input-error";
        else if constexpr (std::is_same_v<T, ToolCall>) return "tool-call";
        else if constexpr (std::is_same_v<T, ToolResult>) return "tool-result";
        else if constexpr (std::is_same_v<T, MediaEvent>) return "media";
        else if constexpr (std::is_same_v<T, StepFinish>) return "step-finish";
        else if constexpr (std::is_same_v<T, Finish>) return "finish";
        else return "raw";
      },
      event);
}

namespace stream_event {

StreamEvent compaction(const CompactionPart &part) { return part; }
StreamEvent stepStart(StepStart event) { return event; }
StreamEvent textStart(TextStart event) { return event; }
StreamEvent textDelta(TextDelta event) { return event; }
StreamEvent textEnd(TextEnd event) { return event; }
StreamEvent reasoningStart(ReasoningStart event) { return event; }
StreamEvent reasoningDelta(ReasoningDelta event) { return event; }
StreamEvent reasoningEnd(ReasoningEnd event) { return event; }
StreamEvent toolInputStart(ToolInputStart event) { return event; }
StreamEvent toolInputDelta(ToolInputDelta event) { return event; }
StreamEvent toolInputEnd(ToolInputEnd event) { return event; }
StreamEvent toolInputError(ToolInputError event) { return event; }
StreamEvent toolCall(ToolCall event) { return event; }

StreamEvent toolCallText(ToolCall event) {
  const std::string raw = event.input.is_string() ? event.input.get<std::string>() : event.input.dump();
  const std::string text = raw.empty() ? "{}" : raw;
  try {
    event.input = lazycode::ai::utils::json::decodeJson(text);
    return event;
  } catch (...) {
    return ToolInputError{event.id, event.name, event.nameSpace, raw};
  }
}

StreamEvent toolResult(ToolResult event) { return event; }
StreamEvent media(MediaEvent event) { return event; }
StreamEvent stepFinish(StepFinish event) { return event; }
StreamEvent finish(Finish event) { return event; }
StreamEvent raw(RawEvent event) { return event; }

}  // namespace stream_event

namespace ResponseFold {

using State = ResponseState;

FinishDetails finish(const FinishDetails &event) { return finishDetails(event); }

State empty() { return State{}; }

State &reduce(State &state, const StreamEvent &event) {
  if (std::holds_alternative<RawEvent>(event)) return state;
  if (!std::holds_alternative<StepStart>(event)) state.output = true;
  if (const auto *finished = std::get_if<Finish>(&event)) {
    if (finished->usage) state.usage = finished->usage;
    state.finish = finishDetails(*finished);
    return state;
  }
  if (const auto *step = std::get_if<StepFinish>(&event)) {
    if (step->usage) state.usage = step->usage;
  }
  std::visit(
      [&](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, CompactionPart>) {
          state.parts.push_back(item);
        } else if constexpr (std::is_same_v<T, TextStart>) {
          ensureSlot(state, "text", item.id, item.native);
        } else if constexpr (std::is_same_v<T, TextDelta>) {
          reduceContentDelta(state, "text", item.id, item.text, item.native);
        } else if constexpr (std::is_same_v<T, TextEnd>) {
          reduceContentEnd(state, "text", item.id, item.text, item.native);
        } else if constexpr (std::is_same_v<T, ReasoningStart>) {
          ensureSlot(state, "reasoning", item.id, item.native);
        } else if constexpr (std::is_same_v<T, ReasoningDelta>) {
          reduceContentDelta(state, "reasoning", item.id, item.text, item.native);
        } else if constexpr (std::is_same_v<T, ReasoningEnd>) {
          reduceContentEnd(state, "reasoning", item.id, item.text, item.native);
        } else if constexpr (std::is_same_v<T, ToolInputError>) {
          state.invalid.push_back(item);
        } else if constexpr (std::is_same_v<T, ToolCall>) {
          state.parts.push_back(AssistantPart(ToolCallPart{item.id, item.name, item.nameSpace, item.input,
                                                           item.providerExecuted, std::nullopt, item.native}));
        } else if constexpr (std::is_same_v<T, ToolResult>) {
          state.parts.push_back(AssistantPart(ToolResultPart{item.id, item.name, item.nameSpace, item.result,
                                                             false, item.providerExecuted, std::nullopt,
                                                             item.native}));
        } else if constexpr (std::is_same_v<T, MediaEvent>) {
          state.parts.push_back(AssistantPart(MediaPart{item.media, std::nullopt, std::nullopt, item.native}));
        }
      },
      event);
  return state;
}

std::optional<TextResponse> complete(const State &state) {
  if (!state.finish) return std::nullopt;
  return result(state.message(), state.usage, *state.finish);
}

TextResponse result(AssistantMessage message, std::optional<Usage> usage, FinishDetails finish) {
  return TextResponse{std::move(message), std::move(usage), std::move(finish)};
}

std::optional<PartialResponse> partial(const State &state) {
  if (!state.output) return std::nullopt;
  return partialOf(state.message());
}

PartialResponse partialOf(const AssistantMessage &message) {
  return PartialResponse{text(Message(message))};
}

}  // namespace ResponseFold

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

using lazycode::ai::schema::AudioMeter;
using lazycode::ai::schema::ImageMeter;
using lazycode::ai::schema::StreamEvent;
using lazycode::ai::schema::Usage;
using lazycode::ai::schema::VideoMeter;

namespace {

void readMeter(ObjectDecoder &fields, const char *key, std::optional<double> &tokens,
               std::optional<double> &first, std::optional<double> &second) {
  if (!fields.has(key)) return;
  ObjectDecoder meter(fields.value()[key]);
  tokens = meter.optional<double>("tokens");
  first = meter.optional<double>("images");
  second = meter.optional<double>("megapixels");
}

Json encodeMeter(const std::optional<double> &tokens, const std::optional<double> &first,
                 const std::optional<double> &second, const char *firstName, const char *secondName) {
  Json out = Json::object();
  put(out, "tokens", tokens);
  put(out, firstName, first);
  put(out, secondName, second);
  return out;
}

}  // namespace

Usage Codec<Usage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Usage out;
  out.contextTokens = fields.optional<double>("contextTokens");
  out.inputTokens = fields.optional<double>("inputTokens");
  out.outputTokens = fields.optional<double>("outputTokens");
  out.nonCachedInputTokens = fields.optional<double>("nonCachedInputTokens");
  out.cacheReadInputTokens = fields.optional<double>("cacheReadInputTokens");
  out.cacheWriteInputTokens = fields.optional<double>("cacheWriteInputTokens");
  out.reasoningTokens = fields.optional<double>("reasoningTokens");
  out.totalTokens = fields.optional<double>("totalTokens");
  out.webSearches = fields.optional<double>("webSearches");
  if (fields.has("image")) {
    Usage::ImageUse use;
    ObjectDecoder modality(fields.value()["image"]);
    if (modality.has("input")) {
      ImageMeter meter;
      readMeter(modality, "input", meter.tokens, meter.images, meter.megapixels);
      use.input = meter;
    }
    if (modality.has("output")) {
      ImageMeter meter;
      readMeter(modality, "output", meter.tokens, meter.images, meter.megapixels);
      use.output = meter;
    }
    out.image = use;
  }
  if (fields.has("audio")) {
    Usage::AudioUse use;
    ObjectDecoder modality(fields.value()["audio"]);
    if (modality.has("input")) {
      AudioMeter meter;
      readMeter(modality, "input", meter.tokens, meter.seconds, meter.seconds);
      use.input = meter;
    }
    if (modality.has("output")) {
      AudioMeter meter;
      readMeter(modality, "output", meter.tokens, meter.seconds, meter.seconds);
      use.output = meter;
    }
    out.audio = use;
  }
  if (fields.has("video")) {
    Usage::VideoUse use;
    ObjectDecoder modality(fields.value()["video"]);
    if (modality.has("input")) {
      VideoMeter meter;
      readMeter(modality, "input", meter.tokens, meter.seconds, meter.seconds);
      use.input = meter;
    }
    if (modality.has("output")) {
      VideoMeter meter;
      readMeter(modality, "output", meter.tokens, meter.seconds, meter.seconds);
      use.output = meter;
    }
    out.video = use;
  }
  if (fields.has("experimental")) {
    ObjectDecoder experimental(fields.value()["experimental"]);
    Usage::Experimental parsed;
    parsed.inputCharacters = experimental.optional<double>("inputCharacters");
    parsed.planCredits = experimental.optional<double>("planCredits");
    out.experimental = parsed;
  }
  if (fields.has("cost")) {
    ObjectDecoder cost(fields.value()["cost"]);
    Usage::Cost parsed;
    parsed.usd = cost.required<double>("usd");
    const std::string source = cost.required<std::string>("source");
    if (source == "provider") parsed.source = Usage::Cost::Source::provider;
    else if (source == "estimate") parsed.source = Usage::Cost::Source::estimate;
    else cost.fail("source", "expected provider or estimate");
    out.cost = parsed;
  }
  out.native = fields.optional<lazycode::ai::schema::NativeMetadata>("native");
  return out;
}

Json Codec<Usage>::encode(const Usage &value) {
  Json out = Json::object();
  put(out, "contextTokens", value.contextTokens);
  put(out, "inputTokens", value.inputTokens);
  put(out, "outputTokens", value.outputTokens);
  put(out, "nonCachedInputTokens", value.nonCachedInputTokens);
  put(out, "cacheReadInputTokens", value.cacheReadInputTokens);
  put(out, "cacheWriteInputTokens", value.cacheWriteInputTokens);
  put(out, "reasoningTokens", value.reasoningTokens);
  put(out, "totalTokens", value.totalTokens);
  put(out, "webSearches", value.webSearches);
  if (value.image) {
    Json image = Json::object();
    if (value.image->input) put(image, "input", encodeMeter(value.image->input->tokens, value.image->input->images, value.image->input->megapixels, "images", "megapixels"));
    if (value.image->output) put(image, "output", encodeMeter(value.image->output->tokens, value.image->output->images, value.image->output->megapixels, "images", "megapixels"));
    out["image"] = image;
  }
  if (value.audio) {
    Json audio = Json::object();
    if (value.audio->input) put(audio, "input", encodeMeter(value.audio->input->tokens, std::nullopt, value.audio->input->seconds, "unused", "seconds"));
    if (value.audio->output) put(audio, "output", encodeMeter(value.audio->output->tokens, std::nullopt, value.audio->output->seconds, "unused", "seconds"));
    out["audio"] = audio;
  }
  if (value.video) {
    Json video = Json::object();
    if (value.video->input) put(video, "input", encodeMeter(value.video->input->tokens, std::nullopt, value.video->input->seconds, "unused", "seconds"));
    if (value.video->output) put(video, "output", encodeMeter(value.video->output->tokens, std::nullopt, value.video->output->seconds, "unused", "seconds"));
    out["video"] = video;
  }
  if (value.experimental) {
    Json experimental = Json::object();
    put(experimental, "inputCharacters", value.experimental->inputCharacters);
    put(experimental, "planCredits", value.experimental->planCredits);
    out["experimental"] = experimental;
  }
  if (value.cost) {
    out["cost"] = Json{{"usd", value.cost->usd},
                       {"source", value.cost->source == Usage::Cost::Source::provider ? "provider" : "estimate"}};
  }
  put(out, "native", value.native);
  return out;
}

StreamEvent Codec<StreamEvent>::decode(const Json &value) {
  using namespace lazycode::ai::schema;
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "compaction") return decodeValue<CompactionPart>(value);
  if (type == "step-start") return StepStart{fields.required<double>("index")};
  if (type == "text-start") return TextStart{fields.required<std::string>("id"), fields.optional<NativeMetadata>("native")};
  if (type == "text-delta") return TextDelta{fields.required<std::string>("id"), fields.required<std::string>("text"), fields.optional<NativeMetadata>("native")};
  if (type == "text-end") return TextEnd{fields.required<std::string>("id"), fields.optional<std::string>("text"), fields.optional<NativeMetadata>("native")};
  if (type == "reasoning-start") return ReasoningStart{fields.required<std::string>("id"), fields.optional<NativeMetadata>("native")};
  if (type == "reasoning-delta") return ReasoningDelta{fields.required<std::string>("id"), fields.required<std::string>("text"), fields.optional<NativeMetadata>("native")};
  if (type == "reasoning-end") return ReasoningEnd{fields.required<std::string>("id"), fields.optional<std::string>("text"), fields.optional<NativeMetadata>("native")};
  if (type == "tool-input-start") return ToolInputStart{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.optional<bool>("providerExecuted"), fields.optional<NativeMetadata>("native")};
  if (type == "tool-input-delta") return ToolInputDelta{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.required<std::string>("text"), fields.optional<Json>("input")};
  if (type == "tool-input-end") return ToolInputEnd{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.optional<NativeMetadata>("native")};
  if (type == "tool-input-error") return ToolInputError{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.required<std::string>("raw")};
  if (type == "tool-call") return ToolCall{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.required<Json>("input"), fields.optional<bool>("providerExecuted"), fields.optional<NativeMetadata>("native")};
  if (type == "tool-result") return ToolResult{fields.required<std::string>("id"), fields.required<std::string>("name"), fields.optional<std::string>("namespace"), fields.required<ToolResultValue>("result"), fields.optional<bool>("providerExecuted"), fields.optional<NativeMetadata>("native")};
  if (type == "media") {
    auto media = fields.required<lazycode::ai::media::Asset>("media");
    auto native = fields.optional<NativeMetadata>("native");
    return MediaEvent{std::move(media), std::move(native)};
  }
  if (type == "step-finish") {
    StepFinish out;
    out.index = fields.required<double>("index");
    out.reason = fields.required<FinishReason>("reason");
    out.detail = fields.optional<std::string>("detail");
    out.raw = fields.optional<std::string>("raw");
    out.usage = fields.optional<Usage>("usage");
    out.native = fields.optional<NativeMetadata>("native");
    return out;
  }
  if (type == "finish") {
    Finish out;
    out.reason = fields.required<FinishReason>("reason");
    out.detail = fields.optional<std::string>("detail");
    out.raw = fields.optional<std::string>("raw");
    out.usage = fields.optional<Usage>("usage");
    out.message = fields.optional<AssistantMessage>("message");
    out.native = fields.optional<NativeMetadata>("native");
    return out;
  }
  if (type == "raw") return RawEvent{fields.required<Json>("data")};
  fields.fail("type", "unknown stream event type");
}

Json Codec<StreamEvent>::encode(const StreamEvent &value) {
  using namespace lazycode::ai::schema;
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, CompactionPart>) return encodeValue(item);
        else {
          Json out = Json::object();
          if constexpr (std::is_same_v<T, StepStart>) { out["type"] = "step-start"; out["index"] = item.index; }
          else if constexpr (std::is_same_v<T, TextStart>) { out["type"]="text-start"; put(out,"id",item.id); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, TextDelta>) { out["type"]="text-delta"; put(out,"id",item.id); put(out,"text",item.text); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, TextEnd>) { out["type"]="text-end"; put(out,"id",item.id); put(out,"text",item.text); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ReasoningStart>) { out["type"]="reasoning-start"; put(out,"id",item.id); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ReasoningDelta>) { out["type"]="reasoning-delta"; put(out,"id",item.id); put(out,"text",item.text); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ReasoningEnd>) { out["type"]="reasoning-end"; put(out,"id",item.id); put(out,"text",item.text); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ToolInputStart>) { out["type"]="tool-input-start"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"providerExecuted",item.providerExecuted); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ToolInputDelta>) { out["type"]="tool-input-delta"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"text",item.text); put(out,"input",item.input); }
          else if constexpr (std::is_same_v<T, ToolInputEnd>) { out["type"]="tool-input-end"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ToolInputError>) { out["type"]="tool-input-error"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"raw",item.raw); }
          else if constexpr (std::is_same_v<T, ToolCall>) { out["type"]="tool-call"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"input",item.input); put(out,"providerExecuted",item.providerExecuted); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, ToolResult>) { out["type"]="tool-result"; put(out,"id",item.id); put(out,"name",item.name); put(out,"namespace",item.nameSpace); put(out,"result",item.result); put(out,"providerExecuted",item.providerExecuted); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, MediaEvent>) { out["type"]="media"; out["media"] = encodeValue(item.media); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, StepFinish>) { out["type"]="step-finish"; out["index"]=item.index; put(out,"reason",std::string(llm::toString(item.reason))); put(out,"detail",item.detail); put(out,"raw",item.raw); put(out,"usage",item.usage); put(out,"native",item.native); }
          else if constexpr (std::is_same_v<T, Finish>) { out["type"]="finish"; put(out,"reason",std::string(llm::toString(item.reason))); put(out,"detail",item.detail); put(out,"raw",item.raw); put(out,"usage",item.usage); put(out,"message",item.message); put(out,"native",item.native); }
          else { out["type"]="raw"; out["data"] = item.data; }
          return out;
        }
      },
      value);
}

}  // namespace lazycode::schema
