#include "schema/file_mutation.hpp"

#include <cstdint>

namespace lazycode::schema::file_mutation {

namespace {

bool isContinuation(std::uint8_t value) { return (value & 0xc0) == 0x80; }

// Node buffer.isUtf8: the whole buffer must be well-formed UTF-8.
bool isUtf8(const std::vector<std::uint8_t> &bytes) {
  size_t index = 0;
  while (index < bytes.size()) {
    const std::uint8_t lead = bytes[index];
    if (lead < 0x80) {
      index++;
      continue;
    }
    size_t width = 0;
    if (lead >= 0xc2 && lead <= 0xdf) {
      width = 2;
    } else if (lead >= 0xe0 && lead <= 0xef) {
      width = 3;
    } else if (lead >= 0xf0 && lead <= 0xf4) {
      width = 4;
    } else {
      return false;
    }
    if (index + width > bytes.size()) return false;
    for (size_t offset = 1; offset < width; offset++) {
      if (!isContinuation(bytes[index + offset])) return false;
    }
    if (width == 3) {
      const std::uint8_t second = bytes[index + 1];
      if (lead == 0xe0 && second < 0xa0) return false;
      if (lead == 0xed && second > 0x9f) return false;
    }
    if (width == 4) {
      const std::uint8_t second = bytes[index + 1];
      if (lead == 0xf0 && second < 0x90) return false;
      if (lead == 0xf4 && second > 0x8f) return false;
    }
    index += width;
  }
  return true;
}

}  // namespace

std::string InvalidUtf8Error::message() const {
  return "file is not valid UTF-8. It was left unchanged because rewriting it as text would replace every byte that "
         "is not UTF-8 with U+FFFD; change it with a tool that preserves its bytes, or convert it to UTF-8 first";
}

asio::awaitable<TextResult> readText(const environment::Files &files, const std::string &target) {
  auto result = co_await files.read(target, std::nullopt);
  if (!result) co_return TextResult::err(std::move(result).error());
  auto bytes = std::move(result).value().bytes;
  co_return TextResult::ok(util::bom::decodeBytes(bytes));
}

asio::awaitable<EditableTextResult> readEditableText(const environment::Files &files, const std::string &target) {
  auto result = co_await files.read(target, std::nullopt);
  if (!result) co_return EditableTextResult::err(EditableTextError{std::move(result).error()});
  auto bytes = std::move(result).value().bytes;
  if (!isUtf8(bytes)) co_return EditableTextResult::err(EditableTextError{InvalidUtf8Error{target}});
  co_return EditableTextResult::ok(util::bom::decodeBytes(bytes));
}

asio::awaitable<OptionalTextResult> readOptionalText(const environment::Files &files, const std::string &target) {
  auto result = co_await files.read(target, std::nullopt);
  if (!result) {
    auto error = std::move(result).error();
    if (std::holds_alternative<environment::NotFound>(error)) {
      co_return OptionalTextResult::ok(std::nullopt);
    }
    co_return OptionalTextResult::err(std::move(error));
  }
  auto bytes = std::move(result).value().bytes;
  co_return OptionalTextResult::ok(util::bom::decodeBytes(bytes));
}

asio::awaitable<TextBomResult> syncTextBom(const environment::Files &files, const std::string &target, bool bom) {
  auto result = co_await files.read(target, std::nullopt);
  if (!result) co_return TextBomResult::err(std::move(result).error());
  auto synced = util::bom::syncBytes(result.value().bytes, bom);
  if (synced.bytes) {
    std::vector<std::uint8_t> bytes(synced.bytes->begin(), synced.bytes->end());
    auto written = co_await files.write(target, bytes);
    if (!written) co_return TextBomResult::err(std::move(written).error());
  }
  co_return TextBomResult::ok(std::move(synced.text));
}

}  // namespace lazycode::schema::file_mutation
