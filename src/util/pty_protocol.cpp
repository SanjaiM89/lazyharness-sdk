#include "util/pty_protocol.hpp"

#include "schema/codec.hpp"

namespace lazycode::util::pty_protocol {

namespace {

using lazycode::schema::Json;

// Decodes one UTF-8 code point at `index`; returns the byte length and sets
// `valid` false on malformed input.
size_t codePoint(std::string_view data, size_t index, uint32_t &cp, bool &valid) {
  const uint8_t first = static_cast<uint8_t>(data[index]);
  auto continuation = [&](size_t offset) {
    return index + offset < data.size() && (static_cast<uint8_t>(data[index + offset]) & 0xC0) == 0x80;
  };
  if (first < 0x80) {
    cp = first;
    valid = true;
    return 1;
  }
  if (first >= 0xC2 && first <= 0xDF) {
    valid = continuation(1);
    if (!valid) return 1;
    cp = ((first & 0x1F) << 6) | (static_cast<uint8_t>(data[index + 1]) & 0x3F);
    return 2;
  }
  if (first >= 0xE0 && first <= 0xEF) {
    if (!continuation(1) || !continuation(2)) {
      valid = false;
      return 1;
    }
    const uint8_t second = static_cast<uint8_t>(data[index + 1]);
    if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0)) {
      valid = false;
      return 1;
    }
    cp = ((first & 0x0F) << 12) | ((second & 0x3F) << 6) | (static_cast<uint8_t>(data[index + 2]) & 0x3F);
    valid = true;
    return 3;
  }
  if (first >= 0xF0 && first <= 0xF4) {
    if (!continuation(1) || !continuation(2) || !continuation(3)) {
      valid = false;
      return 1;
    }
    const uint8_t second = static_cast<uint8_t>(data[index + 1]);
    if ((first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90)) {
      valid = false;
      return 1;
    }
    cp = ((first & 0x07) << 18) | ((second & 0x3F) << 12) |
         ((static_cast<uint8_t>(data[index + 2]) & 0x3F) << 6) |
         (static_cast<uint8_t>(data[index + 3]) & 0x3F);
    valid = true;
    return 4;
  }
  valid = false;
  return 1;
}

}  // namespace

std::vector<uint8_t> metaFrame(int64_t cursor) {
  const std::string json = Json{{"cursor", cursor}}.dump();
  std::vector<uint8_t> out;
  out.reserve(json.size() + 1);
  out.push_back(0);
  out.insert(out.end(), json.begin(), json.end());
  return out;
}

std::vector<std::string> chunks(std::string_view data) {
  std::vector<std::string> out;
  if (data.empty()) return out;
  // Slice on UTF-16 code-unit boundaries like JS String.prototype.slice.
  size_t start = 0;
  size_t units = 0;
  size_t index = 0;
  while (index < data.size()) {
    uint32_t cp = 0;
    bool valid = true;
    const size_t length = codePoint(data, index, cp, valid);
    const size_t weight = valid && cp > 0xFFFF ? 2 : 1;
    if (units + weight > REPLAY_CHUNK && index > start) {
      out.emplace_back(data.substr(start, index - start));
      start = index;
      units = 0;
    }
    units += weight;
    index += length;
  }
  if (start < data.size()) out.emplace_back(data.substr(start));
  return out;
}

std::optional<std::string> decodeInput(std::string_view text) { return std::string(text); }

std::optional<std::string> decodeInput(std::span<const uint8_t> message) {
  // Decode into a valid or empty result; an empty message is valid and
  // produces an empty string, so validate explicitly through the helper.
  std::string out;
  out.reserve(message.size());
  size_t index = 0;
  while (index < message.size()) {
    const uint8_t first = message[index];
    if (first < 0x80) {
      out.push_back(static_cast<char>(first));
      ++index;
      continue;
    }
    auto cont = [&](size_t offset) {
      return index + offset < message.size() && (message[index + offset] & 0xC0) == 0x80;
    };
    size_t length = 0;
    if (first >= 0xC2 && first <= 0xDF) {
      if (!cont(1)) return std::nullopt;
      length = 2;
    } else if (first >= 0xE0 && first <= 0xEF) {
      if (!cont(1) || !cont(2)) return std::nullopt;
      const uint8_t second = message[index + 1];
      if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0)) return std::nullopt;
      length = 3;
    } else if (first >= 0xF0 && first <= 0xF4) {
      if (!cont(1) || !cont(2) || !cont(3)) return std::nullopt;
      const uint8_t second = message[index + 1];
      if ((first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90)) return std::nullopt;
      length = 4;
    } else {
      return std::nullopt;
    }
    out.append(reinterpret_cast<const char *>(message.data() + index), length);
    index += length;
  }
  if (out.size() >= 3 && static_cast<uint8_t>(out[0]) == 0xEF && static_cast<uint8_t>(out[1]) == 0xBB &&
      static_cast<uint8_t>(out[2]) == 0xBF) {
    out.erase(0, 3);
  }
  return out;
}

}  // namespace lazycode::util::pty_protocol
