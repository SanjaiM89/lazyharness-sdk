#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/http_body.hpp"

using namespace lazycode::util::http_body;

namespace {

Response chunks(std::optional<std::string> contentLength, std::vector<std::optional<std::string>> items) {
  auto queue = std::make_shared<std::deque<std::optional<std::string>>>(items.begin(), items.end());
  return Response{
      .contentLength = std::move(contentLength),
      .nextChunk = [queue]() -> std::optional<std::string> {
        if (queue->empty()) return std::nullopt;
        auto item = std::move(queue->front());
        queue->pop_front();
        return item;
      },
  };
}

std::string tooLarge() { return "response too large"; }

}  // namespace

TEST_CASE("bounded response body rejects an oversized declared length before reading") {
  bool read = false;
  Response response{
      .contentLength = "101",
      .nextChunk = [&]() -> std::optional<std::string> {
        read = true;
        return std::string("x");
      },
  };
  const auto result = collectBoundedResponseBody(response, 100, tooLarge);
  REQUIRE_FALSE(result.hasValue());
  CHECK(result.error() == "response too large");
  CHECK_FALSE(read);
}

TEST_CASE("bounded response body parses content-length like Number.parseInt") {
  // Leading whitespace, sign, and trailing junk follow parseInt.
  CHECK(collectBoundedResponseBody(chunks(" 101junk", {}), 100, tooLarge).error() == "response too large");
  CHECK(collectBoundedResponseBody(chunks("+101", {}), 100, tooLarge).error() == "response too large");
  CHECK(collectBoundedResponseBody(chunks("100", {std::string("ok")}), 100, tooLarge).value() == "ok");

  // Invalid, negative, and unsafe lengths are ignored.
  CHECK(collectBoundedResponseBody(chunks("abc", {std::string("ok")}), 100, tooLarge).value() == "ok");
  CHECK(collectBoundedResponseBody(chunks("-1", {std::string("ok")}), 100, tooLarge).value() == "ok");
  CHECK(collectBoundedResponseBody(chunks("9007199254740992", {std::string("ok")}), 100, tooLarge).value() == "ok");
  CHECK(collectBoundedResponseBody(chunks("0", {std::string("ok")}), 100, tooLarge).value() == "ok");
  CHECK(collectBoundedResponseBody(chunks(std::nullopt, {std::string("ok")}), 100, tooLarge).value() == "ok");
}

TEST_CASE("bounded response body enforces the streamed byte limit") {
  // Empty chunks do not affect the count.
  const auto exact = collectBoundedResponseBody(
      chunks(std::nullopt, {std::string("abc"), std::string(), std::string("def")}), 6, tooLarge);
  REQUIRE(exact.hasValue());
  CHECK(exact.value() == "abcdef");

  const auto over = collectBoundedResponseBody(
      chunks(std::nullopt, {std::string("abc"), std::string("def"), std::string("g")}), 6, tooLarge);
  REQUIRE_FALSE(over.hasValue());
  CHECK(over.error() == "response too large");

  const auto single = collectBoundedResponseBody(chunks(std::nullopt, {std::string("1234567")}), 6, tooLarge);
  REQUIRE_FALSE(single.hasValue());
  CHECK(single.error() == "response too large");
}
