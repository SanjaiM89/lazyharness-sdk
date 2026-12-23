#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"

// The shared response-stream lifecycle: open text and reasoning blocks are
// tracked by ID so a protocol emits each start once and closes them at the
// end. A structured refusal decides the finish reason.
namespace lazycode::ai::protocols::utils::lifecycle {

struct State {
  // The response has started streaming events.
  bool started = false;
  std::set<std::string> text;
  std::set<std::string> reasoning;
  // The provider flagged the response as a refusal; see `refused`.
  bool refused = false;

  bool operator==(const State &) const = default;
};

State initial();

// Mark the response as a structured refusal, such as OpenAI's `refusal`
// field; its text stays ordinary text. This is the one place a refusal decides
// the finish: `finish` reports the response's `stop` as `content-filter` with
// raw `refusal`, so a refused answer never reads as a complete one.
State refused(const State &state);

State start(const State &state);

State textStart(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
                std::optional<schema::NativeMetadata> native = std::nullopt);

State textDelta(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
                const std::string &text, std::optional<schema::NativeMetadata> native = std::nullopt);

State reasoningStart(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
                     std::optional<schema::NativeMetadata> native = std::nullopt);

State reasoningDelta(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
                     const std::string &text, std::optional<schema::NativeMetadata> native = std::nullopt);

// Authoritative complete value; replaces accumulated deltas when present.
State reasoningEnd(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
                   std::optional<schema::NativeMetadata> native = std::nullopt,
                   std::optional<std::string> text = std::nullopt);

// Authoritative complete value; replaces accumulated deltas when present.
State textEnd(const State &state, std::vector<schema::StreamEvent> &events, const std::string &id,
              std::optional<schema::NativeMetadata> native = std::nullopt,
              std::optional<std::string> text = std::nullopt);

// Closes every open block, emits the finish event (a refused stop becomes
// `content-filter` with raw `refusal`) and resets the lifecycle.
State finish(const State &state, std::vector<schema::StreamEvent> &events, schema::Finish input);

}  // namespace lazycode::ai::protocols::utils::lifecycle
