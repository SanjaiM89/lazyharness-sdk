#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lazycode::util::sse {

// One dispatched Server-Sent Events message.
struct Event {
  std::optional<std::string> id;
  std::string event;
  std::string data;
};

// A `retry:` directive: callers reconnect after `duration`.
struct Retry {
  std::chrono::milliseconds duration{0};
  std::optional<std::string> lastEventId;
};

using Parsed = std::variant<Event, Retry>;

struct Options {
  // Maximum string code units retained for a pending event (Effect: 10 MiB).
  std::size_t maxEventSize = 10 * 1024 * 1024;
  // Also dispatch an event that names an event but has no data line.
  bool dispatchEmptyNamedEvents = false;
};

struct Error {
  std::size_t maxEventSize = 0;

  std::string message() const;
};

// A stateful Server-Sent Events parser, ported from effect/encoding/Sse.
// Feed decoded text chunks in order; parsed events go to the callback.
class Parser {
 public:
  using OnParse = std::function<void(const Parsed &)>;

  explicit Parser(OnParse onParse, Options options = {});

  // Parses one chunk. Returns the error when the pending event is too large;
  // the parser is reset in that case.
  std::optional<Error> feed(const std::string &chunk);

  void reset();

 private:
  void parseLine(const std::string &line);

  OnParse onParse_;
  Options options_;
  bool isFirstChunk_ = true;
  // Pieces of the unterminated line, joined once when the line ends.
  std::vector<std::string> pending_;
  std::size_t pendingLength_ = 0;
  bool discardTrailingNewline_ = false;
  // Incremented by reset, so feed can stop if the callback resets the parser.
  std::size_t generation_ = 0;

  std::optional<std::string> lastEventId_;
  std::optional<std::string> eventName_;
  std::string data_;
};

}  // namespace lazycode::util::sse
