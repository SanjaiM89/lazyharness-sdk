#include "ai/protocols/utils/lifecycle.hpp"

#include <utility>

namespace lazycode::ai::protocols::utils::lifecycle {

namespace {

using Events = std::vector<schema::StreamEvent>;

void pushTextStart(Events &events, const std::string &id, const std::optional<schema::NativeMetadata> &native) {
  events.push_back(schema::stream_event::textStart(schema::TextStart{.id = id, .native = native}));
}

void pushReasoningStart(Events &events, const std::string &id,
                        const std::optional<schema::NativeMetadata> &native) {
  events.push_back(schema::stream_event::reasoningStart(schema::ReasoningStart{.id = id, .native = native}));
}

State closeOpenBlocks(const State &state, Events &events) {
  for (const auto &id : state.reasoning)
    events.push_back(schema::stream_event::reasoningEnd(schema::ReasoningEnd{.id = id}));
  for (const auto &id : state.text) events.push_back(schema::stream_event::textEnd(schema::TextEnd{.id = id}));
  State out = state;
  out.text.clear();
  out.reasoning.clear();
  return out;
}

}  // namespace

State initial() { return State{}; }

State refused(const State &state) {
  State out = start(state);
  out.refused = true;
  return out;
}

State start(const State &state) {
  if (state.started) return state;
  State out = state;
  out.started = true;
  return out;
}

State textStart(const State &state, Events &events, const std::string &id,
                std::optional<schema::NativeMetadata> native) {
  if (state.text.count(id) != 0) return state;
  State out = start(state);
  pushTextStart(events, id, native);
  out.text.insert(id);
  return out;
}

State textDelta(const State &state, Events &events, const std::string &id, const std::string &text,
                std::optional<schema::NativeMetadata> native) {
  const State started = textStart(state, events, id, native);
  events.push_back(schema::stream_event::textDelta(schema::TextDelta{.id = id, .text = text, .native = native}));
  return started;
}

State reasoningStart(const State &state, Events &events, const std::string &id,
                     std::optional<schema::NativeMetadata> native) {
  if (state.reasoning.count(id) != 0) return state;
  State out = start(state);
  pushReasoningStart(events, id, native);
  out.reasoning.insert(id);
  return out;
}

State reasoningDelta(const State &state, Events &events, const std::string &id, const std::string &text,
                     std::optional<schema::NativeMetadata> native) {
  const State started = reasoningStart(state, events, id, native);
  events.push_back(schema::stream_event::reasoningDelta(schema::ReasoningDelta{.id = id, .text = text, .native = native}));
  return started;
}

State reasoningEnd(const State &state, Events &events, const std::string &id,
                   std::optional<schema::NativeMetadata> native, std::optional<std::string> text) {
  if (state.reasoning.count(id) == 0) return state;
  State out = start(state);
  events.push_back(schema::stream_event::reasoningEnd(schema::ReasoningEnd{.id = id, .text = std::move(text), .native = native}));
  out.reasoning.erase(id);
  return out;
}

State textEnd(const State &state, Events &events, const std::string &id,
              std::optional<schema::NativeMetadata> native, std::optional<std::string> text) {
  if (state.text.count(id) == 0) return state;
  State out = start(state);
  events.push_back(schema::stream_event::textEnd(schema::TextEnd{.id = id, .text = std::move(text), .native = native}));
  out.text.erase(id);
  return out;
}

State finish(const State &state, Events &events, schema::Finish input) {
  State closed = closeOpenBlocks(state, events);
  if (closed.refused && input.reason == schema::FinishReason::stop) {
    input.reason = schema::FinishReason::content_filter;
    input.raw = std::string("refusal");
  }
  events.push_back(schema::stream_event::finish(std::move(input)));
  closed.started = false;
  closed.refused = false;
  return closed;
}

}  // namespace lazycode::ai::protocols::utils::lifecycle
