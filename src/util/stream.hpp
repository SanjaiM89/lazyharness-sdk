#pragma once

#include <asio.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/result.hpp"

namespace lazycode::util {

// A pull-based async stream: an async generator with an error channel.
// `next` returns ok(nullopt) at the end, ok(value) for one item, or err(E).
// Streams are single-pass; copies share the same underlying cursor.
template <class T, class E>
class Stream {
 public:
  using Item = Result<std::optional<T>, E>;
  using Pull = std::function<asio::awaitable<Item>()>;

  Stream() = default;
  explicit Stream(Pull pull) : pull_(std::move(pull)) {}

  asio::awaitable<Item> next() {
    if (!pull_) co_return Item::ok(std::nullopt);
    co_return co_await pull_();
  }

 private:
  Pull pull_;
};

// Effect's Stream.fromArray: each element is one chunk.
template <class T, class E>
Stream<T, E> fromArray(std::vector<T> items) {
  auto state = std::make_shared<std::vector<T>>(std::move(items));
  auto index = std::make_shared<std::size_t>(0);
  return Stream<T, E>([state, index]() -> asio::awaitable<typename Stream<T, E>::Item> {
    if (*index >= state->size()) co_return Stream<T, E>::Item::ok(std::nullopt);
    co_return Stream<T, E>::Item::ok((*state)[(*index)++]);
  });
}

// Effect's Stream.map for a pure function.
template <class T, class E, class F>
auto map(Stream<T, E> source, F fn) -> Stream<std::invoke_result_t<F &, T>, E> {
  using U = std::invoke_result_t<F &, T>;
  using Out = Stream<U, E>;
  using Item = typename Out::Item;
  return Out([source, fn = std::move(fn)]() mutable -> asio::awaitable<Item> {
    auto item = co_await source.next();
    if (!item) co_return Item::err(std::move(item).error());
    if (!item->has_value()) co_return Item::ok(std::nullopt);
    co_return Item::ok(std::invoke(fn, std::move(**item)));
  });
}

// Effect's Stream.filter for a pure predicate.
template <class T, class E, class Pred>
Stream<T, E> filter(Stream<T, E> source, Pred pred) {
  using Item = typename Stream<T, E>::Item;
  return Stream<T, E>([source, pred = std::move(pred)]() mutable -> asio::awaitable<Item> {
    while (true) {
      auto item = co_await source.next();
      if (!item) co_return Item::err(std::move(item).error());
      if (!item->has_value()) co_return Item::ok(std::nullopt);
      T &value = **item;
      if (std::invoke(pred, value)) co_return Item::ok(std::move(value));
    }
  });
}

// Effect's Stream.runCollect: every item, or the first failure.
template <class T, class E>
asio::awaitable<Result<std::vector<T>, E>> runCollect(Stream<T, E> source) {
  std::vector<T> out;
  while (true) {
    auto item = co_await source.next();
    if (!item) co_return Result<std::vector<T>, E>::err(std::move(item).error());
    if (!item->has_value()) break;
    out.push_back(std::move(**item));
  }
  co_return Result<std::vector<T>, E>::ok(std::move(out));
}

// WHATWG UTF-8 decoder (TextDecoder's default non-fatal mode): invalid
// sequences become U+FFFD, and an incomplete tail is flushed as U+FFFD.
class Utf8Decoder {
 public:
  std::string write(std::string_view chunk);
  std::string finish();

 private:
  static void emit(std::string &out, uint32_t codePoint);

  uint32_t codePoint_ = 0;
  int bytesSeen_ = 0;
  int bytesNeeded_ = 0;
  uint8_t lower_ = 0x80;
  uint8_t upper_ = 0xBF;
};

// Effect's Stream.decodeText: UTF-8 bytes to text, keeping split sequences.
template <class E>
Stream<std::string, E> decodeText(Stream<std::string, E> source) {
  using Item = typename Stream<std::string, E>::Item;
  struct State {
    Utf8Decoder decoder;
    bool ended = false;
  };
  auto state = std::make_shared<State>();
  return Stream<std::string, E>([source, state]() mutable -> asio::awaitable<Item> {
    if (state->ended) co_return Item::ok(std::nullopt);
    auto item = co_await source.next();
    if (!item) co_return Item::err(std::move(item).error());
    if (!item->has_value()) {
      state->ended = true;
      co_return Item::ok(state->decoder.finish());
    }
    co_return Item::ok(state->decoder.write(**item));
  });
}

// Effect's Stream.splitLines: lines end at LF, and a CR before it is dropped.
// A final line without a terminator is emitted at the end of the stream.
template <class E>
Stream<std::string, E> splitLines(Stream<std::string, E> source) {
  using Item = typename Stream<std::string, E>::Item;
  struct State {
    std::string buffer;
    bool ended = false;
  };
  auto state = std::make_shared<State>();
  return Stream<std::string, E>([source, state]() mutable -> asio::awaitable<Item> {
    while (true) {
      const std::size_t newline = state->buffer.find('\n');
      if (newline != std::string::npos) {
        std::string line = state->buffer.substr(0, newline);
        state->buffer.erase(0, newline + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        co_return Item::ok(std::move(line));
      }
      if (state->ended) {
        if (state->buffer.empty()) co_return Item::ok(std::nullopt);
        std::string line = std::move(state->buffer);
        state->buffer.clear();
        if (!line.empty() && line.back() == '\r') line.pop_back();
        co_return Item::ok(std::move(line));
      }
      auto item = co_await source.next();
      if (!item) co_return Item::err(std::move(item).error());
      if (!item->has_value()) {
        state->ended = true;
        continue;
      }
      state->buffer += **item;
    }
  });
}

// Effect's Stream.mkString: the whole stream as one string, emitted once.
template <class E>
Stream<std::string, E> mkString(Stream<std::string, E> source) {
  using Item = typename Stream<std::string, E>::Item;
  auto done = std::make_shared<bool>(false);
  return Stream<std::string, E>([source, done]() mutable -> asio::awaitable<Item> {
    if (*done) co_return Item::ok(std::nullopt);
    std::string out;
    while (true) {
      auto item = co_await source.next();
      if (!item) co_return Item::err(std::move(item).error());
      if (!item->has_value()) break;
      out += **item;
    }
    *done = true;
    co_return Item::ok(std::move(out));
  });
}

}  // namespace lazycode::util
