#include "schema/machine_frames.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace lazycode::schema::machine::frames {

namespace {

bool writeFrames(const Carrier &carrier, const SendCipher &cipher, std::span<const uint8_t> message,
                 size_t length) {
  if (length > MAX_MESSAGE) return false;
  const size_t pieces = std::max<size_t>(1, (length + PIECE - 1) / PIECE);
  for (size_t index = 0; index < pieces; ++index) {
    const size_t start = index * PIECE;
    const size_t end = std::min(start + PIECE, length);
    Bytes frame(1 + (end - start));
    frame[0] = start + PIECE >= length ? FINAL : MORE;
    std::copy(message.begin() + static_cast<std::ptrdiff_t>(start),
              message.begin() + static_cast<std::ptrdiff_t>(end), frame.begin() + 1);
    auto encrypted = cipher.encrypt(frame);
    if (!encrypted) return false;
    auto sent = carrier.send(encrypted.value());
    if (!sent) return false;
  }
  return true;
}

}  // namespace

bool continues(std::span<const uint8_t> frame) { return !frame.empty() && frame[0] == MORE; }

BytesResult read(const Carrier &carrier, const ReceiveCipher &cipher) {
  Bytes pieces;
  size_t size = 0;
  while (true) {
    auto received = carrier.receive();
    if (!received) return BytesResult::err(received.error());
    auto decrypted = cipher.decrypt(received.value());
    if (!decrypted) return BytesResult::err(decrypted.error());
    Bytes frame = std::move(decrypted).value();
    const bool empty = frame.empty();
    const uint8_t tag = empty ? 0xff : frame[0];
    if (empty || (tag != FINAL && (tag != MORE || frame.size() != PIECE + 1))) {
      return BytesResult::err("BadFrame");
    }
    size += frame.size() - 1;
    if (size > MAX_MESSAGE) return BytesResult::err("TooLong");
    pieces.insert(pieces.end(), frame.begin() + 1, frame.end());
    if (tag == FINAL) return BytesResult::ok(std::move(pieces));
  }
}

VoidResult write(const Carrier &carrier, const SendCipher &cipher, std::span<const uint8_t> message) {
  if (message.size() > MAX_MESSAGE) return VoidResult::err("TooLong");
  if (!writeFrames(carrier, cipher, message, message.size())) {
    return VoidResult::err("SendFailed");
  }
  return VoidResult::ok();
}

Ciphers rekeying(EncryptFn sendEncrypt, EncryptFn receiveDecrypt, RekeyFn sendRekey, RekeyFn receiveRekey,
                 uint64_t interval, Counted counted) {
  struct State {
    uint64_t sent = 0;
    uint64_t received = 0;
  };
  auto state = std::make_shared<State>(State{counted.sent, counted.received});
  auto sendRekeyShared = std::make_shared<RekeyFn>(std::move(sendRekey));
  auto receiveRekeyShared = std::make_shared<RekeyFn>(std::move(receiveRekey));
  auto sendEncryptShared = std::make_shared<EncryptFn>(std::move(sendEncrypt));
  auto receiveDecryptShared = std::make_shared<EncryptFn>(std::move(receiveDecrypt));

  Ciphers out;
  out.send.encrypt = [state, sendEncryptShared, sendRekeyShared, interval](std::span<const uint8_t> plaintext) {
    auto result = (*sendEncryptShared)(plaintext);
    if (result) {
      ++state->sent;
      if (interval > 0 && state->sent % interval == 0 && *sendRekeyShared) (*sendRekeyShared)();
    }
    return result;
  };
  out.send.rekey = [sendRekeyShared] {
    if (*sendRekeyShared) (*sendRekeyShared)();
  };
  out.receive.decrypt = [state, receiveDecryptShared, receiveRekeyShared,
                         interval](std::span<const uint8_t> ciphertext) {
    auto result = (*receiveDecryptShared)(ciphertext);
    if (result) {
      ++state->received;
      if (interval > 0 && state->received % interval == 0 && *receiveRekeyShared) (*receiveRekeyShared)();
    }
    return result;
  };
  out.receive.rekey = [receiveRekeyShared] {
    if (*receiveRekeyShared) (*receiveRekeyShared)();
  };
  return out;
}

}  // namespace lazycode::schema::machine::frames
