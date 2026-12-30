#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "schema/environment_files.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;
using lazycode::schema::Json;

namespace {

constexpr double KiB = 1024.0;
constexpr double MiB = 1024.0 * KiB;

std::vector<std::uint8_t> concatChunks(const std::vector<std::vector<std::uint8_t>> &chunks) {
  std::vector<std::uint8_t> bytes;
  for (const auto &chunk : chunks) bytes.insert(bytes.end(), chunk.begin(), chunk.end());
  return bytes;
}

std::vector<double> readLengths(const std::vector<ReadRange> &reads) {
  std::vector<double> lengths;
  for (const auto &read : reads) lengths.push_back(read.length);
  return lengths;
}

std::string text(const std::vector<std::uint8_t> &bytes) {
  return std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size());
}

struct FileFixture {
  double size = 0;
  std::vector<ReadRange> reads;
  int inFlight = 0;
  int most = 0;
  double bytes = 0;
  double mostBytes = 0;

  asio::awaitable<Result<std::vector<std::uint8_t>, int>> read(double offset, double length) {
    reads.push_back(ReadRange{offset, length});
    most = std::max(most, ++inFlight);
    bytes += length;
    mostBytes = std::max(mostBytes, bytes);
    asio::steady_timer timer(co_await asio::this_coro::executor);
    timer.expires_after(std::chrono::milliseconds(5));
    co_await timer.async_wait(asio::use_awaitable);
    --inFlight;
    bytes -= length;

    const double end = std::min(size, offset + length);
    const std::size_t count = end > offset ? static_cast<std::size_t>(end - offset) : 0;
    std::vector<std::uint8_t> out(count);
    for (std::size_t i = 0; i < count; ++i) {
      const auto position = static_cast<long long>(offset) + static_cast<long long>(i);
      out[i] = static_cast<std::uint8_t>(position % 251);
    }
    co_return Result<std::vector<std::uint8_t>, int>::ok(std::move(out));
  }
};

}  // namespace

TEST_CASE("follows symlinks without changing stat semantics", "[environment-files]") {
  Files files;
  files.stat = [](const std::string &path) -> asio::awaitable<Result<FileInfo, FileError>> {
    if (path == "/missing") co_return Result<FileInfo, FileError>::err(NotFound{path});
    if (path == "/failed") {
      co_return Result<FileInfo, FileError>::err(Failed{path, Json{{"message", "failed"}}, std::nullopt});
    }
    co_return Result<FileInfo, FileError>::ok(FileInfo{FileType::symlink, 0, 0});
  };
  files.read = [](const std::string &path, std::optional<ReadRange>)
      -> asio::awaitable<Result<FileRead, FileError>> {
    if (path == "/directory-link") {
      co_return Result<FileRead, FileError>::ok(FileRead{FileInfo{FileType::directory, 0, 0}, {}});
    }
    if (path == "/file-link") {
      co_return Result<FileRead, FileError>::ok(FileRead{FileInfo{FileType::file, 0, 0}, {}});
    }
    if (path == "/wrong-kind") {
      co_return Result<FileRead, FileError>::err(WrongKind{path, FileType::directory});
    }
    co_return Result<FileRead, FileError>::err(NotFound{path});
  };

  const auto directory = runAwaitable(typeFollowing(files, "/directory-link"));
  REQUIRE(directory);
  CHECK(directory.value() == FileType::directory);

  const auto file = runAwaitable(typeFollowing(files, "/file-link"));
  REQUIRE(file);
  CHECK(file.value() == FileType::file);

  const auto wrongKind = runAwaitable(typeFollowing(files, "/wrong-kind"));
  REQUIRE(wrongKind);
  CHECK(wrongKind.value() == FileType::directory);

  const auto dangling = runAwaitable(typeFollowing(files, "/dangling-link"));
  REQUIRE_FALSE(dangling);
  CHECK(std::holds_alternative<NotFound>(dangling.error()));
  CHECK(std::get<NotFound>(dangling.error()).path == "/dangling-link");

  const auto missing = runAwaitable(typeFollowing(files, "/missing"));
  REQUIRE_FALSE(missing);
  CHECK(std::holds_alternative<NotFound>(missing.error()));

  const auto failedKind = runAwaitable(typeFollowing(files, "/failed"));
  REQUIRE_FALSE(failedKind);
  CHECK(std::holds_alternative<Failed>(failedKind.error()));

  const auto danglingExists = runAwaitable(exists(files, "/dangling-link"));
  REQUIRE(danglingExists);
  CHECK_FALSE(danglingExists.value());

  const auto fileExists = runAwaitable(exists(files, "/file-link"));
  REQUIRE(fileExists);
  CHECK(fileExists.value());

  const auto failedExists = runAwaitable(exists(files, "/failed"));
  REQUIRE_FALSE(failedExists);
  CHECK(std::holds_alternative<Failed>(failedExists.error()));
}

TEST_CASE("environment files validates read ranges and supports pagination fallbacks", "[environment-files]") {
  CHECK(isValidReadRange(ReadRange{0, 0}));
  CHECK(isValidReadRange(ReadRange{1, 4}));
  CHECK(isValidReadRange(ReadRange{9007199254740991.0, 9007199254740991.0}));
  CHECK_FALSE(isValidReadRange(ReadRange{-1, 4}));
  CHECK_FALSE(isValidReadRange(ReadRange{0, -1}));
  CHECK_FALSE(isValidReadRange(ReadRange{std::nan(""), 4}));
  CHECK_FALSE(isValidReadRange(ReadRange{0, std::numeric_limits<double>::infinity()}));
  CHECK_FALSE(isValidReadRange(ReadRange{9007199254740992.0, 1}));
  CHECK_FALSE(isValidReadRange(ReadRange{1.5, 1}));

  const std::string content = "abcdef";
  auto rangeRead = [&](double offset, double length)
      -> asio::awaitable<Result<std::vector<std::uint8_t>, int>> {
    using ResultType = Result<std::vector<std::uint8_t>, int>;
    const auto start = static_cast<std::size_t>(offset);
    const auto count = static_cast<std::size_t>(length);
    if (start >= content.size()) co_return ResultType::ok({});
    const auto end = std::min(content.size(), start + count);
    std::vector<std::uint8_t> bytes(content.begin() + static_cast<std::ptrdiff_t>(start),
                                    content.begin() + static_cast<std::ptrdiff_t>(end));
    co_return ResultType::ok(std::move(bytes));
  };

  const auto paged = runAwaitable(lazycode::util::runCollect(paginate<int>(
      std::optional<StreamOptions>(StreamOptions{1, 4}), 2.0, rangeRead)));
  REQUIRE(paged);
  REQUIRE(paged.value().size() == 2);
  CHECK(text(paged.value()[0]) == "bc");
  CHECK(text(paged.value()[1]) == "de");

  Files files;
  files.read = [&](const std::string &, std::optional<ReadRange> range)
      -> asio::awaitable<Result<FileRead, FileError>> {
    if (!range) co_return Result<FileRead, FileError>::ok(FileRead{FileInfo{}, std::vector<std::uint8_t>{'x'}});
    const auto start = static_cast<std::size_t>(range->offset);
    const auto count = static_cast<std::size_t>(range->length);
    const auto end = std::min(content.size(), start + count);
    std::vector<std::uint8_t> bytes(content.begin() + static_cast<std::ptrdiff_t>(start),
                                    content.begin() + static_cast<std::ptrdiff_t>(end));
    co_return Result<FileRead, FileError>::ok(FileRead{FileInfo{}, std::move(bytes)});
  };

  const auto fallback = runAwaitable(lazycode::util::runCollect(
      stream(files, "/file", std::optional<StreamOptions>(StreamOptions{1, 4}))));
  REQUIRE(fallback);
  const auto fallbackBytes = concatChunks(fallback.value());
  CHECK(text(fallbackBytes) == "bcde");

  files.stream = [](const std::string &, std::optional<StreamOptions>)
      -> lazycode::util::Stream<std::vector<std::uint8_t>, FileError> {
    return lazycode::util::fromArray<std::vector<std::uint8_t>, FileError>({{'n', 'a', 't'}});
  };
  const auto native = runAwaitable(
      lazycode::util::runCollect(stream(files, "/file", std::optional<StreamOptions>(StreamOptions{0, 3}))));
  REQUIRE(native);
  const auto nativeBytes = concatChunks(native.value());
  CHECK(text(nativeBytes) == "nat");
}

TEST_CASE("reads a small chunk first, doubles up to 4 MiB, keeps three in flight and emits in order",
          "[environment-files]") {
  FileFixture fixture{20.0 * MiB};
  auto reader = [&](double offset, double length) { return fixture.read(offset, length); };
  const auto result = runAwaitable(lazycode::util::runCollect(readAhead<int>(
      std::optional<StreamOptions>(StreamOptions{100, 10.0 * MiB}), reader)));
  REQUIRE(result);
  const auto bytes = concatChunks(result.value());
  CHECK(bytes.size() == static_cast<std::size_t>(10.0 * MiB));
  bool contentMatches = true;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (bytes[i] != static_cast<std::uint8_t>((100 + static_cast<long long>(i)) % 251)) {
      contentMatches = false;
      break;
    }
  }
  CHECK(contentMatches);
  CHECK(readLengths(fixture.reads) ==
        std::vector<double>{256.0 * KiB, 512.0 * KiB, 1.0 * MiB, 2.0 * MiB, 4.0 * MiB,
                            10.0 * MiB - (256.0 * KiB + 512.0 * KiB + 7.0 * MiB)});
  CHECK(fixture.most == 3);
}

TEST_CASE("keeps the bytes in flight within a cap by reading less at once", "[environment-files]") {
  FileFixture fixture{20.0 * MiB};
  auto reader = [&](double offset, double length) { return fixture.read(offset, length); };
  const auto result = runAwaitable(lazycode::util::runCollect(
      readAhead<int>(std::optional<StreamOptions>(StreamOptions{0, 6.0 * MiB}), reader, 4.0 * MiB)));
  REQUIRE(result);
  CHECK(concatChunks(result.value()).size() == static_cast<std::size_t>(6.0 * MiB));
  CHECK(readLengths(fixture.reads) ==
        std::vector<double>{256.0 * KiB, 512.0 * KiB, 1.0 * MiB, 1.0 * MiB, 1.0 * MiB, 1.0 * MiB, 1.0 * MiB,
                            256.0 * KiB});
  CHECK(fixture.most == 3);
  CHECK(fixture.mostBytes == 3.0 * MiB);
}

TEST_CASE("ends at the first short read", "[environment-files]") {
  FileFixture fixture{300.0 * KiB};
  auto reader = [&](double offset, double length) { return fixture.read(offset, length); };
  const auto result = runAwaitable(lazycode::util::runCollect(readAhead<int>(std::nullopt, reader)));
  REQUIRE(result);
  CHECK(concatChunks(result.value()).size() == static_cast<std::size_t>(300.0 * KiB));
  CHECK(fixture.reads.size() <= 4);
}

TEST_CASE("reads no further ahead of the consumer than the reads in flight", "[environment-files]") {
  FileFixture fixture{100.0 * MiB};
  auto reader = [&](double offset, double length) { return fixture.read(offset, length); };
  auto stream = readAhead<int>(std::optional<StreamOptions>(StreamOptions{0, 100.0 * MiB}), reader);
  const auto first = runAwaitable(stream.next());
  REQUIRE(first);
  REQUIRE(first.value().has_value());
  CHECK(fixture.reads.size() <= 4);
}
