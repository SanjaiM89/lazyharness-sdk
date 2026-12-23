#include "util/sse.hpp"

#include <cctype>
#include <limits>

#include "util/js_text.hpp"

namespace lazycode::util::sse {

namespace {

constexpr const char *kBom = "\xEF\xBB\xBF";

bool allDigits(const std::string &value) {
  if (value.empty()) return false;
  for (const char character : value) {
    if (std::isdigit(static_cast<unsigned char>(character)) == 0) return false;
  }
  return true;
}

}  // namespace

std::string Error::message() const {
  return "Pending SSE event exceeded the maximum size of " + std::to_string(maxEventSize);
}

Parser::Parser(OnParse onParse, Options options) : onParse_(std::move(onParse)), options_(options) { reset(); }

void Parser::reset() {
  ++generation_;
  isFirstChunk_ = true;
  pending_.clear();
  pendingLength_ = 0;
  discardTrailingNewline_ = false;
  lastEventId_.reset();
  eventName_.reset();
  data_.clear();
}

std::optional<Error> Parser::feed(const std::string &chunk) {
  // Empty chunks must not consume the leading BOM check below.
  if (chunk.empty()) return std::nullopt;

  std::string text = chunk;
  // Strip a UTF-8 byte order mark at the start of the stream.
  if (isFirstChunk_ && text.rfind(kBom, 0) == 0) text.erase(0, 3);
  isFirstChunk_ = false;

  const std::size_t length = text.size();
  const std::size_t currentGeneration = generation_;
  std::size_t position = 0;

  while (position < length) {
    // Skip the LF of a CRLF, whose CR may have ended the previous chunk.
    if (discardTrailingNewline_) {
      discardTrailingNewline_ = false;
      if (text[position] == '\n') {
        ++position;
        continue;
      }
    }

    std::size_t lineEnd = position;
    while (lineEnd < length && text[lineEnd] != '\r' && text[lineEnd] != '\n') ++lineEnd;

    if (lineEnd == length) {
      pending_.push_back(text.substr(position));
      pendingLength_ += jsLength(std::string_view(text).substr(position));
      break;
    }

    discardTrailingNewline_ = text[lineEnd] == '\r';

    std::string line = text.substr(position, lineEnd - position);
    if (!pending_.empty()) {
      pending_.push_back(line);
      line.clear();
      for (const auto &piece : pending_) line += piece;
      pending_.clear();
      pendingLength_ = 0;
    }
    parseLine(line);

    if (generation_ != currentGeneration) return std::nullopt;

    position = lineEnd + 1;
  }

  if (pendingLength_ + jsLength(data_) > options_.maxEventSize) {
    Error error{options_.maxEventSize};
    reset();
    return error;
  }
  return std::nullopt;
}

void Parser::parseLine(const std::string &line) {
  if (line.empty()) {
    // End of event. Clear the state first so a throwing callback cannot leak
    // it into the next event.
    const bool named = eventName_.has_value() && !eventName_->empty();
    const std::string event = named ? *eventName_ : "message";
    const std::string eventData = data_;
    eventName_.reset();
    data_.clear();
    if (!eventData.empty() || (options_.dispatchEmptyNamedEvents && named)) {
      onParse_(Event{lastEventId_, event, eventData.substr(0, eventData.size() - 1)});
    }
    return;
  }

  const std::size_t colon = line.find(':');
  std::string field = line;
  std::string value;
  if (colon != std::string::npos) {
    field = line.substr(0, colon);
    const std::size_t start = colon + 1 < line.size() && line[colon + 1] == ' ' ? colon + 2 : colon + 1;
    value = line.substr(start);
  }

  if (field == "data") {
    data_ += value + "\n";
  } else if (field == "event") {
    eventName_ = value;
  } else if (field == "id" && value.find('\0') == std::string::npos) {
    lastEventId_ = value;
  } else if (field == "retry" && allDigits(value)) {
    // Values longer than a millisecond count are clamped instead of throwing.
    long long millis = 0;
    for (const char digit : value) {
      const long long number = digit - '0';
      if (millis > (std::numeric_limits<long long>::max() - number) / 10) {
        millis = std::numeric_limits<long long>::max();
        break;
      }
      millis = millis * 10 + number;
    }
    Retry retry;
    retry.duration = std::chrono::milliseconds(millis);
    retry.lastEventId = lastEventId_;
    onParse_(retry);
  }
}

}  // namespace lazycode::util::sse
