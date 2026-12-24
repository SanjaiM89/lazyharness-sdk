#include "util/mime.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <stdexcept>

#include "ai/utils/media_type.hpp"
#include "util/base64.hpp"

namespace lazycode::util::mime {

namespace {

bool startsWith(const std::vector<uint8_t> &bytes, std::initializer_list<int> prefix) {
  if (bytes.size() < prefix.size()) return false;
  size_t index = 0;
  for (const int value : prefix) {
    if (bytes[index++] != static_cast<uint8_t>(value)) return false;
  }
  return true;
}

std::string ascii(const std::vector<uint8_t> &bytes, size_t start, size_t end) {
  std::string out;
  const size_t last = std::min(end, bytes.size());
  for (size_t index = start; index < last; ++index) out.push_back(static_cast<char>(bytes[index]));
  return out;
}

uint32_t readLE32(const std::vector<uint8_t> &bytes, size_t offset) {
  return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 16) | (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

bool isContinuation(uint8_t byte) { return (byte & 0xC0) == 0x80; }

bool validUtf8Prefix(const std::vector<uint8_t> &bytes) {
  size_t index = 0;
  while (index < bytes.size()) {
    const uint8_t first = bytes[index];
    if (first <= 0x7F) {
      ++index;
      continue;
    }
    size_t need = 0;
    uint8_t low = 0x80;
    uint8_t high = 0xBF;
    if (first >= 0xC2 && first <= 0xDF) {
      need = 1;
    } else if (first == 0xE0) {
      need = 2;
      low = 0xA0;
    } else if ((first >= 0xE1 && first <= 0xEC) || (first >= 0xEE && first <= 0xEF)) {
      need = 2;
    } else if (first == 0xED) {
      need = 2;
      high = 0x9F;
    } else if (first == 0xF0) {
      need = 3;
      low = 0x90;
    } else if (first >= 0xF1 && first <= 0xF3) {
      need = 3;
    } else if (first == 0xF4) {
      need = 3;
      high = 0x8F;
    } else {
      return false;
    }
    if (index + 1 >= bytes.size()) return true;  // Incomplete trailing sequence.
    const uint8_t second = bytes[index + 1];
    if (second < low || second > high) return false;
    for (size_t offset = 2; offset <= need; ++offset) {
      if (index + offset >= bytes.size()) return true;  // Incomplete trailing sequence.
      if (!isContinuation(bytes[index + offset])) return false;
    }
    index += need + 1;
  }
  return true;
}

bool isText(const std::vector<uint8_t> &bytes) {
  if (bytes.empty()) return true;
  if (std::find(bytes.begin(), bytes.end(), uint8_t{0}) != bytes.end()) return false;
  if (!validUtf8Prefix(bytes)) return false;
  size_t controls = 0;
  for (const uint8_t byte : bytes) {
    if (byte < 9 || (byte > 13 && byte < 32)) ++controls;
  }
  return static_cast<double>(controls) / static_cast<double>(bytes.size()) <= 0.3;
}

bool isJsWhitespace(uint32_t cp) {
  switch (cp) {
    case 0x09:
    case 0x0A:
    case 0x0B:
    case 0x0C:
    case 0x0D:
    case 0x20:
    case 0xA0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202F:
    case 0x205F:
    case 0x3000:
    case 0xFEFF:
      return true;
    default:
      return cp >= 0x2000 && cp <= 0x200A;
  }
}

size_t nextCodePoint(std::string_view value, size_t index, uint32_t &cp) {
  const uint8_t first = static_cast<uint8_t>(value[index]);
  size_t length = 1;
  if (first < 0x80) {
    cp = first;
  } else if ((first & 0xE0) == 0xC0 && index + 1 < value.size()) {
    length = 2;
    cp = ((first & 0x1F) << 6) | (static_cast<uint8_t>(value[index + 1]) & 0x3F);
  } else if ((first & 0xF0) == 0xE0 && index + 2 < value.size()) {
    length = 3;
    cp = ((first & 0x0F) << 12) | ((static_cast<uint8_t>(value[index + 1]) & 0x3F) << 6) |
         (static_cast<uint8_t>(value[index + 2]) & 0x3F);
  } else if ((first & 0xF8) == 0xF0 && index + 3 < value.size()) {
    length = 4;
    cp = ((first & 0x07) << 18) | ((static_cast<uint8_t>(value[index + 1]) & 0x3F) << 12) |
         ((static_cast<uint8_t>(value[index + 2]) & 0x3F) << 6) | (static_cast<uint8_t>(value[index + 3]) & 0x3F);
  } else {
    cp = 0xFFFD;
  }
  return length;
}

bool hasWhitespace(std::u16string_view value) {
  for (const char16_t unit : value) {
    if (isJsWhitespace(unit)) return true;
  }
  return false;
}

bool hasWhitespace(std::string_view value) {
  size_t index = 0;
  while (index < value.size()) {
    uint32_t cp = 0;
    index += nextCodePoint(value, index, cp);
    if (isJsWhitespace(cp)) return true;
  }
  return false;
}

std::string stripWhitespace(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  size_t index = 0;
  while (index < value.size()) {
    const size_t start = index;
    uint32_t cp = 0;
    index += nextCodePoint(value, index, cp);
    if (!isJsWhitespace(cp)) out.append(value.substr(start, index - start));
  }
  return out;
}

std::u16string utf8ToUtf16(std::string_view value) {
  std::u16string out;
  size_t index = 0;
  while (index < value.size()) {
    const size_t start = index;
    uint32_t cp = 0;
    index += nextCodePoint(value, index, cp);
    if (index - start == 1 && cp == 0xFFFD && static_cast<uint8_t>(value[start]) >= 0x80) {
      out.push_back(static_cast<char16_t>(0xFFFD));
    } else if (cp <= 0xFFFF) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    }
  }
  return out;
}

std::string utf16ToUtf8(std::u16string_view value) {
  std::string out;
  out.reserve(value.size());
  for (size_t index = 0; index < value.size(); ++index) {
    uint32_t cp = value[index];
    if (cp >= 0xD800 && cp <= 0xDBFF && index + 1 < value.size() && value[index + 1] >= 0xDC00 &&
        value[index + 1] <= 0xDFFF) {
      cp = 0x10000 + ((cp - 0xD800) << 10) + (value[++index] - 0xDC00);
    }
    if (cp <= 0x7F) {
      out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

bool validBase64(std::string_view value) {
  if (value.empty() || value.size() % 4 == 1) return false;
  size_t padding = 0;
  for (size_t index = 0; index < value.size(); ++index) {
    const char c = value[index];
    const bool isPad = c == '=';
    if (isPad) {
      ++padding;
      if (padding > 2) return false;
      continue;
    }
    if (padding > 0) return false;
    const bool alnum = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' ||
                       c == '/';
    if (!alnum) return false;
  }
  if (!value.empty() && value.back() == '=' && value.size() % 4 != 0) return false;
  return true;
}

}  // namespace

std::optional<std::string> detectMedia(const std::vector<uint8_t> &bytes) {
  if (startsWith(bytes, {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A})) return "image/png";
  if (startsWith(bytes, {0xFF, 0xD8, 0xFF})) return "image/jpeg";
  const std::string signature = ascii(bytes, 0, 6);
  if (signature == "GIF87a" || signature == "GIF89a") return "image/gif";
  if (bytes.size() >= 18 && startsWith(bytes, {0x42, 0x4D})) {
    const uint32_t pixels = readLE32(bytes, 10);
    const uint32_t dib = readLE32(bytes, 14);
    switch (dib) {
      case 12:
      case 16:
      case 40:
      case 52:
      case 56:
      case 64:
      case 108:
      case 124:
        if (pixels >= 14 + dib) return "image/bmp";
        break;
      default:
        break;
    }
  }
  if (startsWith(bytes, {0x25, 0x50, 0x44, 0x46, 0x2D})) return "application/pdf";
  if (startsWith(bytes, {0x52, 0x49, 0x46, 0x46}) && bytes.size() >= 12 &&
      bytes[8] == 0x57 && bytes[9] == 0x45 && bytes[10] == 0x42 && bytes[11] == 0x50) {
    return "image/webp";
  }
  const auto container = ai::utils::media_type::detectMediaType(bytes);
  if (container &&
      (container->rfind("audio/", 0) == 0 || container->rfind("video/", 0) == 0 || *container == "image/avif" ||
       *container == "image/heic")) {
    return container;
  }
  // PDF header appearing after some prefix in the first kilobyte.
  const size_t sliceLength = std::min<size_t>(bytes.size(), 1024);
  for (size_t start = 1; start + 8 <= sliceLength; ++start) {
    if (!(bytes[start] == '%' && bytes[start + 1] == 'P' && bytes[start + 2] == 'D' && bytes[start + 3] == 'F' &&
          bytes[start + 4] == '-'))
      continue;
    auto isDigit = [](uint8_t value) { return value >= '0' && value <= '9'; };
    if (!isDigit(bytes[start + 5]) || bytes[start + 6] != '.' || !isDigit(bytes[start + 7])) continue;
    size_t index = start + 8;
    while (index < sliceLength && isJsWhitespace(bytes[index])) ++index;
    if (index >= sliceLength || bytes[index] != '%') continue;
    if (index + 4 >= sliceLength) continue;
    bool binary = true;
    for (size_t offset = 1; offset <= 4; ++offset) {
      if (bytes[index + offset] < 0x80) {
        binary = false;
        break;
      }
    }
    if (!binary) continue;
    const std::vector<uint8_t> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(start));
    if (isText(prefix) && !isText(bytes)) return "application/pdf";
    break;
  }
  return std::nullopt;
}

std::string detect(const std::vector<uint8_t> &bytes) {
  if (const auto media = detectMedia(bytes)) return *media;
  return isText(bytes) ? "text/plain" : "application/octet-stream";
}

std::string essence(std::string_view value) {
  const size_t semicolon = value.find(';');
  std::string type(value.substr(0, semicolon == std::string_view::npos ? value.size() : semicolon));
  auto isTrimSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
  while (!type.empty() && isTrimSpace(static_cast<unsigned char>(type.front()))) type.erase(type.begin());
  while (!type.empty() && isTrimSpace(static_cast<unsigned char>(type.back()))) type.pop_back();
  for (char &c : type) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return type;
}

bool isValidBase64(std::string_view value) {
  if (value.empty()) return false;
  if (!hasWhitespace(value)) return validBase64(value);
  return validBase64(stripWhitespace(value));
}

std::optional<std::string> detectMediaFromBase64(std::string_view value) {
  const std::u16string units = utf8ToUtf16(value);
  std::u16string sample;
  const std::u16string prefix = units.substr(0, std::min<size_t>(units.size(), 96));
  if (hasWhitespace(prefix)) {
    const std::u16string first = units.substr(0, std::min<size_t>(units.size(), 256));
    for (const char16_t unit : first) {
      if (!isJsWhitespace(unit)) sample.push_back(unit);
    }
  } else {
    sample = units;
  }
  const std::u16string head = sample.substr(0, std::min<size_t>(sample.size(), 64));
  if (head.size() < 4) return std::nullopt;
  const size_t usable = head.size() - (head.size() % 4);
  try {
    const std::vector<uint8_t> bytes = base64ToBytes(utf16ToUtf8(head.substr(0, usable)));
    return detectMedia(bytes);
  } catch (const std::invalid_argument &) {
    return std::nullopt;
  }
}

bool isTextual(std::string_view value) {
  if (value.empty()) return true;
  auto starts = [value](std::string_view prefix) { return value.rfind(prefix, 0) == 0; };
  auto ends = [value](std::string_view suffix) {
    return value.size() >= suffix.size() && value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  return starts("text/") || value == "application/json" || ends("+json") || value == "application/xml" ||
         ends("+xml") || value == "application/javascript" || value == "application/x-javascript";
}

const std::set<std::string> &audioVideo() {
  static const std::set<std::string> value = {
      "audio/wav",  "audio/mpeg", "audio/aiff", "audio/aac",  "audio/ogg", "audio/flac",
      "audio/mp4",  "video/mp4",  "video/mpeg", "video/quicktime", "video/x-msvideo", "video/x-flv",
      "video/webm", "video/x-ms-wmv", "video/3gpp",
  };
  return value;
}

}  // namespace lazycode::util::mime
