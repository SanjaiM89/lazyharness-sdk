#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "util/result.hpp"

namespace lazycode::schema::machine::frames {

// What the link carries once its handshake is done. Each carrier message is
// one Noise transport message, and its plaintext is one frame: a tag byte,
// then a piece of an application message as UTF-8 JSON.
//
//   0x00  final   the last or only piece of a message, of any length, empty included
//   0x01  more    a piece the next frame continues, always exactly PIECE bytes
inline constexpr uint8_t FINAL = 0;
inline constexpr uint8_t MORE = 1;
// Noise's authentication tag, which every frame ends with, so nothing shorter
// is ever a frame.
inline constexpr size_t MIN_FRAME = 16;
// Noise's largest message, so nothing longer is ever a frame.
inline constexpr size_t MAX_FRAME = 65535;
// Noise's largest message less its 16-byte tag and the frame's tag byte.
inline constexpr size_t PIECE = MAX_FRAME - MIN_FRAME - 1;
// The largest message either side sends or accepts, in bytes of JSON.
inline constexpr size_t MAX_MESSAGE = 160 * 1024 * 1024;

// Whether a frame's plaintext is a piece the next frame continues, so its
// message is still half across.
bool continues(std::span<const uint8_t> frame);

using Bytes = std::vector<uint8_t>;
using BytesResult = lazycode::Result<Bytes, std::string>;
using VoidResult = lazycode::Result<void, std::string>;
using EncryptFn = std::function<BytesResult(std::span<const uint8_t>)>;
using RekeyFn = std::function<void()>;

struct SendCipher {
  EncryptFn encrypt;
  RekeyFn rekey;
};

struct ReceiveCipher {
  EncryptFn decrypt;
  RekeyFn rekey;
};

struct Ciphers {
  SendCipher send;
  ReceiveCipher receive;
};

// The carrier's two sides: receiving one transport frame and sending one.
struct Carrier {
  std::function<BytesResult()> receive;
  std::function<VoidResult(std::span<const uint8_t>)> send;
};

// The next message's bytes, reassembled from its frames, failing on a bad
// frame or a message over MAX_MESSAGE. Errors are "BadFrame", "TooLong" or the
// carrier/cipher error.
BytesResult read(const Carrier &carrier, const ReceiveCipher &cipher);

// Sends one message as frames, in order, refusing one over MAX_MESSAGE before
// anything is sent.
VoidResult write(const Carrier &carrier, const SendCipher &cipher, std::span<const uint8_t> message);

struct Counted {
  uint64_t sent = 0;
  uint64_t received = 0;
};

// Each direction rekeys itself after every `interval`th transport message it
// carries. Both sides count the same messages, so nothing on the wire says
// when. A restored transport passes its nonce counts as the starting point.
Ciphers rekeying(EncryptFn sendEncrypt, EncryptFn receiveDecrypt, RekeyFn sendRekey, RekeyFn receiveRekey,
                 uint64_t interval, Counted counted = {});

}  // namespace lazycode::schema::machine::frames
