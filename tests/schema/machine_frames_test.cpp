#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <string>
#include <vector>

#include "schema/machine_frames.hpp"

namespace {

using namespace lazycode::schema::machine::frames;

struct Wire {
  std::deque<std::vector<uint8_t>> outgoing;
  std::deque<std::vector<uint8_t>> incoming;

  Carrier side() {
    return Carrier{
        [this]() -> BytesResult {
          if (incoming.empty()) return BytesResult::err("Closed");
          auto frame = std::move(incoming.front());
          incoming.pop_front();
          return BytesResult::ok(std::move(frame));
        },
        [this](std::span<const uint8_t> frame) -> VoidResult {
          outgoing.emplace_back(frame.begin(), frame.end());
          return VoidResult::ok();
        },
    };
  }

  Ciphers plain() {
    auto identity = [](std::span<const uint8_t> bytes) -> BytesResult {
      return BytesResult::ok(std::vector<uint8_t>(bytes.begin(), bytes.end()));
    };
    return Ciphers{SendCipher{identity, {}}, ReceiveCipher{identity, {}}};
  }
};

std::vector<uint8_t> bytes(const std::string &text) { return std::vector<uint8_t>(text.begin(), text.end()); }

}  // namespace

TEST_CASE("frames split and reassemble messages with final and more tags", "[schema][machine-frames]") {
  Wire wire;
  auto sender = wire.side();
  auto ciphers = wire.plain();

  CHECK(continues(std::vector<uint8_t>{MORE, 1, 2}));
  CHECK_FALSE(continues(std::vector<uint8_t>{FINAL, 1, 2}));
  CHECK_FALSE(continues(std::vector<uint8_t>{}));

  // Empty message still sends one final frame.
  REQUIRE(write(sender, ciphers.send, {}).hasValue());
  REQUIRE(wire.outgoing.size() == 1);
  CHECK(wire.outgoing.front() == std::vector<uint8_t>{FINAL});
  wire.outgoing.pop_front();

  // Exactly PIECE fits in one final frame.
  std::vector<uint8_t> one(PIECE, 0x61);
  REQUIRE(write(sender, ciphers.send, one).hasValue());
  REQUIRE(wire.outgoing.size() == 1);
  CHECK(wire.outgoing.front().size() == PIECE + 1);
  CHECK(wire.outgoing.front()[0] == FINAL);
  wire.outgoing.pop_front();

  // PIECE + 1 splits into more + final.
  std::vector<uint8_t> split = one;
  split.push_back(0x62);
  REQUIRE(write(sender, ciphers.send, split).hasValue());
  REQUIRE(wire.outgoing.size() == 2);
  CHECK(wire.outgoing[0].size() == PIECE + 1);
  CHECK(wire.outgoing[0][0] == MORE);
  CHECK(wire.outgoing[1].size() == 2);
  CHECK(wire.outgoing[1][0] == FINAL);

  // Feed the two frames into a reader and reassemble.
  Wire reader;
  reader.incoming = wire.outgoing;
  auto readerSide = reader.side();
  auto readBack = read(readerSide, ciphers.receive);
  REQUIRE(readBack.hasValue());
  CHECK(readBack.value() == split);

  // Empty message reads back empty.
  Wire empty;
  empty.incoming.push_back(std::vector<uint8_t>{FINAL});
  auto emptySide = empty.side();
  auto emptyRead = read(emptySide, ciphers.receive);
  REQUIRE(emptyRead.hasValue());
  CHECK(emptyRead.value().empty());
}

TEST_CASE("frames reject bad tags, short more pieces and carrier errors", "[schema][machine-frames]") {
  auto ciphers = Wire{}.plain();

  auto reject = [&](std::vector<uint8_t> frame, const std::string &error) {
    Wire wire;
    wire.incoming.push_back(std::move(frame));
    auto side = wire.side();
    auto result = read(side, ciphers.receive);
    REQUIRE_FALSE(result.hasValue());
    CHECK(result.error() == error);
  };

  reject({}, "BadFrame");
  reject({2, 1}, "BadFrame");
  reject({MORE, 1, 2}, "BadFrame");

  // Carrier failure propagates before decryption.
  Wire closed;
  auto closedSide = closed.side();
  auto closedRead = read(closedSide, ciphers.receive);
  REQUIRE_FALSE(closedRead.hasValue());
  CHECK(closedRead.error() == "Closed");

  // Cipher failure propagates.
  Wire wire;
  wire.incoming.push_back({FINAL, 1});
  auto side = wire.side();
  ReceiveCipher failing{[](std::span<const uint8_t>) -> BytesResult { return BytesResult::err("Decrypt"); }, {}};
  auto failed = read(side, failing);
  REQUIRE_FALSE(failed.hasValue());
  CHECK(failed.error() == "Decrypt");

  // Send side stops on cipher failure.
  Wire out;
  auto outSide = out.side();
  SendCipher failSend{[](std::span<const uint8_t>) -> BytesResult { return BytesResult::err("Encrypt"); }, {}};
  auto writeFailed = write(outSide, failSend, bytes("hello"));
  REQUIRE_FALSE(writeFailed.hasValue());
  CHECK(writeFailed.error() == "SendFailed");
  CHECK(out.outgoing.empty());
}

TEST_CASE("rekeying counts transport messages in each direction", "[schema][machine-frames]") {
  int sendRekeys = 0;
  int receiveRekeys = 0;
  int sendCount = 0;
  int receiveCount = 0;
  auto identity = [](std::span<const uint8_t> value) -> BytesResult {
    return BytesResult::ok(std::vector<uint8_t>(value.begin(), value.end()));
  };
  auto ciphers = rekeying(
      [&](std::span<const uint8_t> value) {
        ++sendCount;
        return identity(value);
      },
      [&](std::span<const uint8_t> value) {
        ++receiveCount;
        return identity(value);
      },
      [&] { ++sendRekeys; }, [&] { ++receiveRekeys; }, 2, Counted{1, 1});

  // Starting at nonce count 1, the first message in each direction completes an interval.
  Bytes small{1};
  REQUIRE(ciphers.send.encrypt(small).hasValue());
  REQUIRE(ciphers.receive.decrypt(small).hasValue());
  CHECK(sendRekeys == 1);
  CHECK(receiveRekeys == 1);
  REQUIRE(ciphers.send.encrypt(small).hasValue());
  REQUIRE(ciphers.receive.decrypt(small).hasValue());
  CHECK(sendRekeys == 1);
  CHECK(receiveRekeys == 1);
  REQUIRE(ciphers.send.encrypt(small).hasValue());
  CHECK(sendRekeys == 2);
  CHECK(sendCount == 3);
  CHECK(receiveCount == 2);

  // A failed encrypt does not advance the count.
  auto withFailure = rekeying(
      [](std::span<const uint8_t>) -> BytesResult { return BytesResult::err("Encrypt"); },
      identity, [&] { ++sendRekeys; }, [&] { ++receiveRekeys; }, 1);
  REQUIRE_FALSE(withFailure.send.encrypt(small).hasValue());
  CHECK(sendRekeys == 2);
}

TEST_CASE("frame limits match the Noise transport constants", "[schema][machine-frames]") {
  CHECK(MIN_FRAME == 16);
  CHECK(MAX_FRAME == 65535);
  CHECK(PIECE == 65518);
  CHECK(MAX_MESSAGE == 160 * 1024 * 1024);

  // An over-limit send fails before touching the carrier.
  Wire wire;
  auto side = wire.side();
  auto ciphers = wire.plain();
  std::vector<uint8_t> huge(MAX_MESSAGE + 1);
  auto result = write(side, ciphers.send, huge);
  REQUIRE_FALSE(result.hasValue());
  CHECK(result.error() == "TooLong");
  CHECK(wire.outgoing.empty());
}
