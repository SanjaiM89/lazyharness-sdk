#include "util/js_text.hpp"

#include <algorithm>

namespace lazycode::util {

std::u16string utf8ToUtf16(std::string_view text) {
  std::u16string out;
  out.reserve(text.size());
  size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    if (lead < 0x80) {
      out.push_back(static_cast<char16_t>(lead));
      index += 1;
      continue;
    }
    size_t needed = 0;
    char32_t code = 0;
    char32_t minimum = 0;
    if ((lead & 0xe0) == 0xc0) {
      needed = 1;
      code = lead & 0x1f;
      minimum = 0x80;
    } else if ((lead & 0xf0) == 0xe0) {
      needed = 2;
      code = lead & 0x0f;
      minimum = 0x800;
    } else if ((lead & 0xf8) == 0xf0) {
      needed = 3;
      code = lead & 0x07;
      minimum = 0x10000;
    } else {
      out.push_back(0xfffd);
      index += 1;
      continue;
    }
    if (index + needed >= text.size()) {
      // Not enough continuation bytes.
      out.push_back(0xfffd);
      index += 1;
      continue;
    }
    bool valid = true;
    for (size_t offset = 1; offset <= needed; offset++) {
      const auto next = static_cast<unsigned char>(text[index + offset]);
      if ((next & 0xc0) != 0x80) {
        valid = false;
        break;
      }
      code = (code << 6) | (next & 0x3f);
    }
    if (!valid || code < minimum || code > 0x10ffff) {
      out.push_back(0xfffd);
      index += 1;
      continue;
    }
    index += needed + 1;
    if (code >= 0x10000) {
      code -= 0x10000;
      out.push_back(static_cast<char16_t>(0xd800 + (code >> 10)));
      out.push_back(static_cast<char16_t>(0xdc00 + (code & 0x3ff)));
    } else {
      out.push_back(static_cast<char16_t>(code));
    }
  }
  return out;
}

std::string utf16ToUtf8(std::u16string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t index = 0; index < text.size(); index++) {
    char32_t code = text[index];
    if (code >= 0xd800 && code <= 0xdbff) {
      if (index + 1 < text.size() && text[index + 1] >= 0xdc00 && text[index + 1] <= 0xdfff) {
        code = 0x10000 + ((code - 0xd800) << 10) + (text[index + 1] - 0xdc00);
        index++;
      } else {
        code = 0xfffd;
      }
    } else if (code >= 0xdc00 && code <= 0xdfff) {
      code = 0xfffd;
    }
    if (code < 0x80) {
      out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
      out.push_back(static_cast<char>(0xc0 | (code >> 6)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else if (code < 0x10000) {
      out.push_back(static_cast<char>(0xe0 | (code >> 12)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else {
      out.push_back(static_cast<char>(0xf0 | (code >> 18)));
      out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    }
  }
  return out;
}

size_t jsLength(std::string_view text) { return utf8ToUtf16(text).size(); }

std::u16string jsSliceUtf16(std::u16string_view text, int64_t start, int64_t end) {
  const auto length = static_cast<int64_t>(text.size());
  const auto relative = [length](int64_t index) {
    if (index < 0) return std::max<int64_t>(length + index, 0);
    return std::min(index, length);
  };
  const int64_t from = relative(start);
  const int64_t to = relative(end);
  if (from >= to) return {};
  return std::u16string(text.substr(static_cast<size_t>(from), static_cast<size_t>(to - from)));
}

std::string jsSlice(std::string_view text, int64_t start, int64_t end) {
  return utf16ToUtf8(jsSliceUtf16(utf8ToUtf16(text), start, end));
}

bool isWellFormed(std::u16string_view text) {
  for (size_t index = 0; index < text.size(); index++) {
    const char16_t code = text[index];
    if (code >= 0xd800 && code <= 0xdbff) {
      if (index + 1 >= text.size() || text[index + 1] < 0xdc00 || text[index + 1] > 0xdfff) return false;
      index++;
    } else if (code >= 0xdc00 && code <= 0xdfff) {
      return false;
    }
  }
  return true;
}

std::u16string toWellFormed(std::u16string_view text) {
  std::u16string out;
  out.reserve(text.size());
  for (size_t index = 0; index < text.size(); index++) {
    const char16_t code = text[index];
    if (code >= 0xd800 && code <= 0xdbff) {
      if (index + 1 < text.size() && text[index + 1] >= 0xdc00 && text[index + 1] <= 0xdfff) {
        out.push_back(code);
        out.push_back(text[++index]);
      } else {
        out.push_back(static_cast<char16_t>(0xfffd));
      }
    } else if (code >= 0xdc00 && code <= 0xdfff) {
      out.push_back(static_cast<char16_t>(0xfffd));
    } else {
      out.push_back(code);
    }
  }
  return out;
}

}  // namespace lazycode::util
