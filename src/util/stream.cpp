#include "util/stream.hpp"

namespace lazycode::util {

void Utf8Decoder::emit(std::string &out, uint32_t codePoint) {
  if (codePoint <= 0x7F) {
    out.push_back(static_cast<char>(codePoint));
  } else if (codePoint <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else if (codePoint <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  }
}

std::string Utf8Decoder::write(std::string_view chunk) {
  std::string out;
  std::size_t position = 0;
  while (position < chunk.size()) {
    const auto byte = static_cast<uint8_t>(chunk[position]);
    if (bytesNeeded_ == 0) {
      if (byte <= 0x7F) {
        out.push_back(static_cast<char>(byte));
      } else if (byte >= 0xC2 && byte <= 0xDF) {
        bytesNeeded_ = 1;
        codePoint_ = byte & 0x1F;
      } else if (byte >= 0xE0 && byte <= 0xEF) {
        if (byte == 0xE0) lower_ = 0xA0;
        if (byte == 0xED) upper_ = 0x9F;
        bytesNeeded_ = 2;
        codePoint_ = byte & 0x0F;
      } else if (byte >= 0xF0 && byte <= 0xF4) {
        if (byte == 0xF0) lower_ = 0x90;
        if (byte == 0xF4) upper_ = 0x8F;
        bytesNeeded_ = 3;
        codePoint_ = byte & 0x07;
      } else {
        emit(out, 0xFFFD);
      }
      ++position;
      continue;
    }
    if (byte < lower_ || byte > upper_) {
      bytesNeeded_ = 0;
      bytesSeen_ = 0;
      codePoint_ = 0;
      lower_ = 0x80;
      upper_ = 0xBF;
      emit(out, 0xFFFD);
      // Reprocess this byte as the start of a new sequence.
      continue;
    }
    lower_ = 0x80;
    upper_ = 0xBF;
    codePoint_ = (codePoint_ << 6) | (byte & 0x3F);
    ++bytesSeen_;
    ++position;
    if (bytesSeen_ == bytesNeeded_) {
      emit(out, codePoint_);
      bytesNeeded_ = 0;
      bytesSeen_ = 0;
      codePoint_ = 0;
    }
  }
  return out;
}

std::string Utf8Decoder::finish() {
  std::string out;
  if (bytesNeeded_ != 0) emit(out, 0xFFFD);
  bytesNeeded_ = 0;
  bytesSeen_ = 0;
  codePoint_ = 0;
  lower_ = 0x80;
  upper_ = 0xBF;
  return out;
}

}  // namespace lazycode::util
