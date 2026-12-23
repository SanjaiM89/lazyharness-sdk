#include "ai/loop.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::ai::loop {
namespace {

using schema::Usage;

// The call to replay for input that was not valid JSON. Providers require an
// object input, so it is empty.
schema::ToolCallPart invalidCall(const schema::ToolInputError &event) {
  return schema::ToolCallPart{event.id, event.name, event.nameSpace, lazycode::schema::Json::object(),
                              std::nullopt, std::nullopt, std::nullopt};
}

// Add the replayed calls for invalid input to the assistant message, so each
// tool result has its call.
schema::AssistantMessage withInvalidCalls(schema::AssistantMessage message,
                                          const std::vector<schema::ToolCallPart> &calls) {
  if (calls.empty()) return message;
  for (const auto &call : calls) message.content.push_back(schema::AssistantPart(call));
  return message;
}

std::optional<double> addCount(const std::optional<double> &left, const std::optional<double> &right) {
  if (!left && !right) return std::nullopt;
  return left.value_or(0) + right.value_or(0);
}

// Adds each named field of a meter, keeping the meter only when one side has it.
template <class Meter, class... Fields>
std::optional<Meter> addMeter(const std::optional<Meter> &left, const std::optional<Meter> &right,
                             Fields Meter::*... fields) {
  if (!left || !right) return left ? left : right;
  Meter out = *left;
  ((out.*fields = addCount((*left).*fields, (*right).*fields)), ...);
  return out;
}

std::optional<Usage::ImageUse> addImage(const std::optional<Usage::ImageUse> &left,
                                       const std::optional<Usage::ImageUse> &right) {
  if (!left || !right) return left ? left : right;
  Usage::ImageUse out;
  const auto meter = [](const std::optional<schema::ImageMeter> &a, const std::optional<schema::ImageMeter> &b) {
    return addMeter(a, b, &schema::ImageMeter::tokens, &schema::ImageMeter::images,
                    &schema::ImageMeter::megapixels);
  };
  out.input = meter(left->input, right->input);
  out.output = meter(left->output, right->output);
  return out;
}

std::optional<Usage::AudioUse> addAudio(const std::optional<Usage::AudioUse> &left,
                                       const std::optional<Usage::AudioUse> &right) {
  if (!left || !right) return left ? left : right;
  Usage::AudioUse out;
  const auto meter = [](const std::optional<schema::AudioMeter> &a, const std::optional<schema::AudioMeter> &b) {
    return addMeter(a, b, &schema::AudioMeter::tokens, &schema::AudioMeter::seconds);
  };
  out.input = meter(left->input, right->input);
  out.output = meter(left->output, right->output);
  return out;
}

std::optional<Usage::VideoUse> addVideo(const std::optional<Usage::VideoUse> &left,
                                       const std::optional<Usage::VideoUse> &right) {
  if (!left || !right) return left ? left : right;
  Usage::VideoUse out;
  const auto meter = [](const std::optional<schema::VideoMeter> &a, const std::optional<schema::VideoMeter> &b) {
    return addMeter(a, b, &schema::VideoMeter::tokens, &schema::VideoMeter::seconds);
  };
  out.input = meter(left->input, right->input);
  out.output = meter(left->output, right->output);
  return out;
}

std::optional<Usage::Experimental> addExperimental(const std::optional<Usage::Experimental> &left,
                                                   const std::optional<Usage::Experimental> &right) {
  if (!left || !right) return left ? left : right;
  return addMeter(left, right, &Usage::Experimental::inputCharacters, &Usage::Experimental::planCredits);
}

std::optional<Usage::Cost> addCost(const std::optional<Usage::Cost> &left,
                                  const std::optional<Usage::Cost> &right) {
  if (!left || !right) return left ? left : right;
  Usage::Cost out;
  out.usd = left->usd + right->usd;
  out.source = left->source == Usage::Cost::Source::provider && right->source == Usage::Cost::Source::provider
                   ? Usage::Cost::Source::provider
                   : Usage::Cost::Source::estimate;
  return out;
}

}  // namespace

std::vector<tool_runtime::PendingCall> pendingCalls(const schema::TextResponse &response,
                                                    const std::vector<schema::ToolInputError> &invalid) {
  if (response.finish.reason == schema::FinishReason::length) return {};
  std::vector<tool_runtime::PendingCall> out;
  for (const auto &call : schema::toolCalls(response.message)) {
    if (call.providerExecuted == true) continue;
    tool_runtime::PendingCall pending;
    pending.call = call;
    out.push_back(std::move(pending));
  }
  for (const auto &event : invalid) {
    tool_runtime::PendingCall pending;
    pending.call = invalidCall(event);
    pending.error =
        "Invalid tool arguments: the input is not valid JSON. Received: " + event.raw;
    out.push_back(std::move(pending));
  }
  return out;
}

schema::AssistantMessage stepAssistant(const schema::TextResponse &response,
                                       const std::vector<tool_runtime::PendingCall> &calls) {
  std::vector<schema::ToolCallPart> invalid;
  for (const auto &item : calls) {
    if (item.error) invalid.push_back(item.call);
  }
  return withInvalidCalls(response.message, invalid);
}

std::vector<schema::Message> stepMessages(const schema::TextResponse &response,
                                          const std::vector<tool_runtime::PendingCall> &calls,
                                          const std::vector<tool_runtime::DispatchResult> &results) {
  std::vector<schema::Message> out;
  out.push_back(schema::Message(stepAssistant(response, calls)));
  for (std::size_t index = 0; index < calls.size(); ++index) {
    schema::ToolResultPart part;
    part.id = calls[index].call.id;
    part.name = calls[index].call.name;
    part.nameSpace = calls[index].call.nameSpace;
    if (index < results.size()) part.result = results[index].result;
    part.native = calls[index].call.native;
    out.push_back(schema::tool({std::move(part)}));
  }
  return out;
}

std::optional<Usage> addUsage(const std::optional<Usage> &total, const std::optional<Usage> &step) {
  if (!total || !step) return total ? total : step;
  Usage out = *total;
  // Context size describes the latest call, not a running total.
  out.contextTokens = step->contextTokens ? step->contextTokens : total->contextTokens;
  out.inputTokens = addCount(total->inputTokens, step->inputTokens);
  out.outputTokens = addCount(total->outputTokens, step->outputTokens);
  out.nonCachedInputTokens = addCount(total->nonCachedInputTokens, step->nonCachedInputTokens);
  out.cacheReadInputTokens = addCount(total->cacheReadInputTokens, step->cacheReadInputTokens);
  out.cacheWriteInputTokens = addCount(total->cacheWriteInputTokens, step->cacheWriteInputTokens);
  out.reasoningTokens = addCount(total->reasoningTokens, step->reasoningTokens);
  out.totalTokens = addCount(total->totalTokens, step->totalTokens);
  out.webSearches = addCount(total->webSearches, step->webSearches);
  out.image = addImage(total->image, step->image);
  out.audio = addAudio(total->audio, step->audio);
  out.video = addVideo(total->video, step->video);
  out.experimental = addExperimental(total->experimental, step->experimental);
  out.cost = addCost(total->cost, step->cost);
  // Provider-native payloads are per-step, not additive across steps.
  out.native = std::nullopt;
  return out;
}

}  // namespace lazycode::ai::loop
