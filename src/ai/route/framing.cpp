#include "ai/route/framing.hpp"

#include <memory>
#include <utility>
#include <vector>

#include "ai/utils/provider_codes.hpp"
#include "util/sse.hpp"

namespace lazycode::ai::route::framing {

namespace {

using Item = util::Stream<std::string, schema::AIError>::Item;

schema::AIError invalidOutput(const std::string &chunk, const util::sse::Error &error) {
  schema::InvalidOutput reason;
  reason.message = error.message();
  reason.body = chunk;
  reason.route = "sse";
  reason.code = utils::provider_codes::reportedCode(chunk, std::nullopt);
  reason.cause = schema::Defect{"SseError", error.message(), std::nullopt};
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

// JavaScript's String.trim removes Unicode whitespace; lines are normally
// ASCII, so only ASCII whitespace is tested here.
bool isBlank(const std::string &line) {
  for (const char character : line) {
    const auto byte = static_cast<unsigned char>(character);
    if (byte != ' ' && byte != '\t' && byte != '\r' && byte != '\n' && byte != '\v' && byte != '\f') return false;
  }
  return true;
}

}  // namespace

util::Stream<std::string, schema::AIError> sseFraming(ByteStream bytes,
                                                      const std::optional<std::set<std::string>> &events,
                                                      bool includeDone) {
  struct State {
    std::vector<std::string> frames;
    std::size_t index = 0;
  };
  auto state = std::make_shared<State>();
  auto parser = std::make_shared<util::sse::Parser>([state, events, includeDone](const util::sse::Parsed &parsed) {
    const auto *event = std::get_if<util::sse::Event>(&parsed);
    if (event == nullptr) return;
    const std::string &data = event->data;
    if (data.empty()) return;
    if (events.has_value() && events->count(event->event) == 0) return;
    // Some OpenAI-compatible proxies serialize an empty flush as a bare
    // `data: null`. No protocol has a null event.
    if (data == "null") return;
    // Vertex AI partner models send their keepalive comment as data.
    if (data == ": keepalive") return;
    if (data == "[DONE]" && !includeDone && !(events.has_value() && event->event != "message")) return;
    state->frames.push_back(data);
  });

  return util::Stream<std::string, schema::AIError>(
      [bytes = std::move(bytes), state, parser]() mutable -> asio::awaitable<Item> {
        while (true) {
          if (state->index < state->frames.size()) co_return Item::ok(state->frames[state->index++]);
          auto item = co_await bytes.next();
          if (!item) co_return Item::err(std::move(item).error());
          if (!item->has_value()) co_return Item::ok(std::nullopt);
          const std::string &chunk = **item;
          if (const auto error = parser->feed(chunk)) co_return Item::err(invalidOutput(chunk, *error));
        }
      });
}

const Definition<std::string> sse{
    [](ByteStream bytes) { return sseFraming(std::move(bytes)); },
};

Definition<std::string> sseWithDone() {
  return Definition<std::string>{[](ByteStream bytes) { return sseFraming(std::move(bytes), std::nullopt, true); }};
}

Definition<std::string> sseEvents(std::set<std::string> events) {
  return Definition<std::string>{[events = std::move(events)](ByteStream bytes) {
    return sseFraming(std::move(bytes), events, false);
  }};
}

const Definition<std::string> lines{
    [](ByteStream bytes) {
      return util::filter(util::splitLines(util::decodeText(std::move(bytes))),
                          [](const std::string &line) { return !isBlank(line); });
    },
};

const Definition<std::string> document{
    [](ByteStream bytes) { return util::mkString(util::decodeText(std::move(bytes))); },
};

}  // namespace lazycode::ai::route::framing
