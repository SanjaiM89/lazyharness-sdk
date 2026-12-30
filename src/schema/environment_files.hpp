#pragma once

#include <algorithm>
#include <asio.hpp>
#include <asio/experimental/awaitable_operators.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/environment.hpp"
#include "util/stream.hpp"

namespace lazycode::schema::environment {

using asio::experimental::awaitable_operators::operator&&;

struct FileRead {
  FileInfo info;
  std::vector<std::uint8_t> bytes;
};

struct ReadRange {
  double offset = 0;
  double length = 0;
};

struct StreamOptions {
  std::optional<double> offset;
  std::optional<double> bytesToRead;
};

// The Files contract over an environment backend. Optional callbacks are empty
// when the backend does not expose that capability.
struct Files {
  std::function<asio::awaitable<Result<FileRead, FileError>>(const std::string &, std::optional<ReadRange>)> read;
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &, const std::vector<std::uint8_t> &)>
      write;
  std::function<asio::awaitable<Result<FileInfo, FileError>>(const std::string &)> stat;
  std::function<asio::awaitable<Result<std::vector<DirEntry>, FileError>>(const std::string &)> list;
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &)> remove;
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &, const std::string &)> move;
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &)> mkdir;
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &, const std::vector<std::uint8_t> &)>
      append;
  std::function<asio::awaitable<Result<std::string, FileError>>(const std::string &)> realpath;
  std::function<util::Stream<std::vector<std::uint8_t>, FileError>(const std::string &, std::optional<StreamOptions>)>
      stream;
  // The generic error channel of writeStream collapses to FileError here.
  std::function<asio::awaitable<Result<void, FileError>>(const std::string &,
                                                         util::Stream<std::vector<std::uint8_t>, FileError>)>
      writeStream;
};

constexpr double REMOTE_CHUNK_BYTES = 4.0 * 1024.0 * 1024.0;
constexpr double FIRST_CHUNK_BYTES = 256.0 * 1024.0;
constexpr std::size_t READS_AHEAD = 3;

inline bool isValidReadRange(const ReadRange &range) {
  constexpr double maxSafeInteger = 9007199254740991.0;
  auto safeInteger = [&](double value) {
    return std::isfinite(value) && std::floor(value) == value && std::abs(value) <= maxSafeInteger;
  };
  return safeInteger(range.offset) && range.offset >= 0 && safeInteger(range.length) && range.length >= 0;
}

// Derives a follow-stat kind from the lstat-like Files contract. A dangling
// symlink fails with NotFound.
asio::awaitable<Result<FileType, FileError>> typeFollowing(Files &files, const std::string &path);

// Follows a final symlink, so a dangling symlink does not exist.
asio::awaitable<Result<bool, FileError>> exists(Files &files, const std::string &path);

// Reads a backend in bounded chunks, honoring optional offset and byte cap.
template <class E>
util::Stream<std::vector<std::uint8_t>, E> paginate(
    const std::optional<StreamOptions> &options, std::function<double()> chunkBytes,
    std::function<asio::awaitable<Result<std::vector<std::uint8_t>, E>>(double, double)> read) {
  using Out = util::Stream<std::vector<std::uint8_t>, E>;
  using Item = typename Out::Item;

  const double start = std::max(0.0, options && options->offset ? *options->offset : 0.0);
  const double end = !options || !options->bytesToRead
                         ? std::numeric_limits<double>::infinity()
                         : start + std::max(0.0, *options->bytesToRead);
  if (end <= start) return Out();

  struct State {
    double offset = 0;
    double end = 0;
    bool done = false;
  };
  auto state = std::make_shared<State>(State{start, end, false});
  return Out([state, chunkBytes = std::move(chunkBytes), read = std::move(read)]() mutable
                 -> asio::awaitable<Item> {
    if (state->done) co_return Item::ok(std::nullopt);
    while (true) {
      const double size = chunkBytes();
      const double length = std::min(size, state->end - state->offset);
      auto result = co_await read(state->offset, length);
      if (!result) {
        state->done = true;
        co_return Item::err(std::move(result).error());
      }
      auto bytes = std::move(result).value();
      const double next = state->offset + static_cast<double>(bytes.size());
      const bool done = static_cast<double>(bytes.size()) < length || next >= state->end;
      state->offset = next;
      if (!bytes.empty()) {
        if (done) state->done = true;
        co_return Item::ok(std::move(bytes));
      }
      if (done) {
        state->done = true;
        co_return Item::ok(std::nullopt);
      }
    }
  });
}

template <class E>
util::Stream<std::vector<std::uint8_t>, E> paginate(
    const std::optional<StreamOptions> &options, double chunkBytes,
    std::function<asio::awaitable<Result<std::vector<std::uint8_t>, E>>(double, double)> read) {
  return paginate<E>(options, [chunkBytes] { return chunkBytes; }, std::move(read));
}

// Bounded read-ahead: the first read goes alone, later reads double up to the
// remote chunk size, and batches keep at most READS_AHEAD reads in flight with
// results emitted in request order.
template <class E>
util::Stream<std::vector<std::uint8_t>, E> readAhead(
    const std::optional<StreamOptions> &options,
    std::function<asio::awaitable<Result<std::vector<std::uint8_t>, E>>(double, double)> read,
    double inFlight = std::numeric_limits<double>::infinity(), std::function<double()> chunkBytes = {}) {
  using Out = util::Stream<std::vector<std::uint8_t>, E>;
  using Item = typename Out::Item;

  const double start = std::max(0.0, options && options->offset ? *options->offset : 0.0);
  const double end = !options || !options->bytesToRead
                         ? std::numeric_limits<double>::infinity()
                         : start + std::max(0.0, *options->bytesToRead);
  if (end <= start) return Out();

  double largest = REMOTE_CHUNK_BYTES;
  while (largest > 1.0 && largest * static_cast<double>(READS_AHEAD) > inFlight) largest /= 2.0;
  if (!chunkBytes) chunkBytes = [] { return REMOTE_CHUNK_BYTES; };

  struct Range {
    double offset = 0;
    double length = 0;
  };
  struct State {
    bool started = false;
    bool ended = false;
    double restOffset = 0;
    double restSize = 0;
    std::deque<Result<std::vector<std::uint8_t>, E>> pending;
  };
  auto state = std::make_shared<State>();

  return Out([state, read = std::move(read), chunkBytes = std::move(chunkBytes), start, end, largest]() mutable
                 -> asio::awaitable<Item> {
    while (true) {
      if (!state->pending.empty()) {
        auto next = std::move(state->pending.front());
        state->pending.pop_front();
        if (!next) {
          state->ended = true;
          state->pending.clear();
          co_return Item::err(std::move(next).error());
        }
        co_return Item::ok(std::move(next).value());
      }
      if (state->ended) co_return Item::ok(std::nullopt);

      if (!state->started) {
        state->started = true;
        const double cap = std::min(largest, chunkBytes());
        const double first = std::min({FIRST_CHUNK_BYTES, cap, end - start});
        auto result = co_await read(start, first);
        if (!result) {
          state->ended = true;
          co_return Item::err(std::move(result).error());
        }
        auto bytes = std::move(result).value();
        const bool shortRead = static_cast<double>(bytes.size()) < first;
        state->restOffset = start + first;
        state->restSize = std::min(FIRST_CHUNK_BYTES * 2.0, largest);
        if (shortRead) state->ended = true;
        if (!bytes.empty()) co_return Item::ok(std::move(bytes));
        if (state->ended) co_return Item::ok(std::nullopt);
        continue;
      }

      if (state->restOffset >= end) {
        state->ended = true;
        continue;
      }

      std::vector<Range> ranges;
      while (ranges.size() < READS_AHEAD && state->restOffset < end) {
        const double cap = std::min(largest, chunkBytes());
        const double length = std::min({state->restSize, cap, end - state->restOffset});
        ranges.push_back(Range{state->restOffset, length});
        state->restOffset += length;
        state->restSize = std::min(state->restSize * 2.0, largest);
      }

      std::vector<Result<std::vector<std::uint8_t>, E>> results;
      results.reserve(ranges.size());
      if (ranges.size() == 1) {
        results.push_back(co_await read(ranges[0].offset, ranges[0].length));
      } else if (ranges.size() == 2) {
        auto first = read(ranges[0].offset, ranges[0].length);
        auto second = read(ranges[1].offset, ranges[1].length);
        auto both = co_await (std::move(first) && std::move(second));
        results.push_back(std::move(std::get<0>(both)));
        results.push_back(std::move(std::get<1>(both)));
      } else if (ranges.size() == 3) {
        auto first = read(ranges[0].offset, ranges[0].length);
        auto second = read(ranges[1].offset, ranges[1].length);
        auto third = read(ranges[2].offset, ranges[2].length);
        auto all = co_await ((std::move(first) && std::move(second)) && std::move(third));
        results.push_back(std::move(std::get<0>(all)));
        results.push_back(std::move(std::get<1>(all)));
        results.push_back(std::move(std::get<2>(all)));
      }

      for (std::size_t index = 0; index < results.size(); ++index) {
        auto &result = results[index];
        if (!result) {
          state->pending.push_back(std::move(result));
          state->ended = true;
          break;
        }
        auto bytes = std::move(result).value();
        const bool shortRead = static_cast<double>(bytes.size()) < ranges[index].length;
        if (!bytes.empty()) {
          state->pending.push_back(Result<std::vector<std::uint8_t>, E>::ok(std::move(bytes)));
        }
        if (shortRead) {
          state->ended = true;
          break;
        }
      }
    }
  });
}

template <class E>
util::Stream<std::vector<std::uint8_t>, E> readAhead(
    const std::optional<StreamOptions> &options,
    std::function<asio::awaitable<Result<std::vector<std::uint8_t>, E>>(double, double)> read, double inFlight,
    double chunkBytes) {
  return readAhead<E>(options, std::move(read), inFlight, [chunkBytes] { return chunkBytes; });
}

// Streams a file using the backend's native stream when available, or chunked
// read pagination otherwise.
util::Stream<std::vector<std::uint8_t>, FileError> stream(Files &files, const std::string &path,
                                                          std::optional<StreamOptions> options = std::nullopt);

}  // namespace lazycode::schema::environment
