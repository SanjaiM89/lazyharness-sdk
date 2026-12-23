#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lazycode::util {

// JavaScript string semantics: strings are sequences of UTF-16 code units.
std::u16string utf8ToUtf16(std::string_view text);
std::string utf16ToUtf8(std::u16string_view text);

size_t jsLength(std::string_view text);
std::u16string jsSliceUtf16(std::u16string_view text, int64_t start, int64_t end);
std::string jsSlice(std::string_view text, int64_t start, int64_t end);
bool isWellFormed(std::u16string_view text);
// Lone surrogates replaced with U+FFFD, like String.prototype.toWellFormed.
std::u16string toWellFormed(std::u16string_view text);

}  // namespace lazycode::util
