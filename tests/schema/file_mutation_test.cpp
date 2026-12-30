#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "schema/environment_files.hpp"
#include "schema/file_mutation.hpp"
#include "../support/awaitable.hpp"

using lazycode::Result;
using lazycode::schema::Json;
using lazycode::schema::environment::Failed;
using lazycode::schema::environment::FileError;
using lazycode::schema::environment::FileInfo;
using lazycode::schema::environment::FileRead;
using lazycode::schema::environment::Files;
using lazycode::schema::environment::FileType;
using lazycode::schema::environment::NotFound;
using lazycode::schema::environment::ReadRange;
using lazycode::schema::environment::WrongKind;
using namespace lazycode::schema::file_mutation;

namespace {

std::vector<std::uint8_t> bytes(std::string_view value) {
  return std::vector<std::uint8_t>(value.begin(), value.end());
}

std::string textOf(const std::vector<std::uint8_t> &value) {
  return std::string(reinterpret_cast<const char *>(value.data()), value.size());
}

struct MemFiles {
  std::map<std::string, std::vector<std::uint8_t>> content;
  std::map<std::string, FileError> readErrors;
  std::map<std::string, FileError> writeErrors;
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>> writes;

  Files files() {
    Files out;
    out.read = [this](const std::string &path,
                      std::optional<ReadRange>) -> asio::awaitable<Result<FileRead, FileError>> {
      if (const auto error = readErrors.find(path); error != readErrors.end()) {
        co_return Result<FileRead, FileError>::err(error->second);
      }
      const auto found = content.find(path);
      if (found == content.end()) co_return Result<FileRead, FileError>::err(NotFound{path});
      FileRead result;
      result.info = FileInfo{FileType::file, static_cast<double>(found->second.size()), 0};
      result.bytes = found->second;
      co_return Result<FileRead, FileError>::ok(std::move(result));
    };
    out.write = [this](const std::string &path,
                       const std::vector<std::uint8_t> &value) -> asio::awaitable<Result<void, FileError>> {
      if (const auto error = writeErrors.find(path); error != writeErrors.end()) {
        co_return Result<void, FileError>::err(error->second);
      }
      writes.emplace_back(path, value);
      content[path] = value;
      co_return Result<void, FileError>::ok();
    };
    return out;
  }
};

}  // namespace

TEST_CASE("reads text and decodes a leading UTF-8 BOM", "[file-mutation]") {
  MemFiles mem;
  mem.content["/plain"] = bytes("hello");
  mem.content["/bom"] = bytes("\xEF\xBB\xBFhello");
  mem.content["/multi"] = bytes("\xEF\xBB\xBF\xEF\xBB\xBFx");
  mem.content["/invalid"] = bytes("hi \xFF");
  mem.readErrors["/failed"] = Failed{"/failed", Json{{"message", "io"}}, std::nullopt};
  const Files files = mem.files();

  const auto plain = runAwaitable(readText(files, "/plain"));
  REQUIRE(plain.hasValue());
  CHECK_FALSE(plain.value().bom);
  CHECK(plain.value().text == "hello");

  const auto bom = runAwaitable(readText(files, "/bom"));
  REQUIRE(bom.hasValue());
  CHECK(bom.value().bom);
  CHECK(bom.value().text == "hello");

  const auto multi = runAwaitable(readText(files, "/multi"));
  REQUIRE(multi.hasValue());
  CHECK(multi.value().bom);
  CHECK(multi.value().text == "x");

  // readText decodes invalid bytes with replacement characters rather than rejecting.
  const auto invalid = runAwaitable(readText(files, "/invalid"));
  REQUIRE(invalid.hasValue());
  CHECK_FALSE(invalid.value().bom);
  CHECK(invalid.value().text == "hi \xEF\xBF\xBD");

  const auto missing = runAwaitable(readText(files, "/missing"));
  REQUIRE_FALSE(missing.hasValue());
  REQUIRE(std::holds_alternative<NotFound>(missing.error()));
  CHECK(std::get<NotFound>(missing.error()).path == "/missing");

  const auto failed = runAwaitable(readText(files, "/failed"));
  REQUIRE_FALSE(failed.hasValue());
  REQUIRE(std::holds_alternative<Failed>(failed.error()));
  CHECK(std::get<Failed>(failed.error()).path == "/failed");
}

TEST_CASE("refuses invalid UTF-8 when reading editable text", "[file-mutation]") {
  MemFiles mem;
  mem.content["/bom"] = bytes("\xEF\xBB\xBFhello");
  mem.content["/max"] = bytes("\xF4\x8F\xBF\xBF");
  mem.content["/truncated"] = bytes("\xC3");
  mem.content["/overlong"] = bytes("\xC0\xAF");
  mem.content["/surrogate"] = bytes("\xED\xA0\x80");
  mem.content["/lead"] = bytes("\xFF");
  mem.content["/trailing"] = bytes("ok \x80");
  mem.content["/too-high"] = bytes("\xF4\x90\x80\x80");
  mem.readErrors["/wrong"] = WrongKind{"/wrong", FileType::directory};
  const Files files = mem.files();

  const auto bom = runAwaitable(readEditableText(files, "/bom"));
  REQUIRE(bom.hasValue());
  CHECK(bom.value().bom);
  CHECK(bom.value().text == "hello");

  const auto max = runAwaitable(readEditableText(files, "/max"));
  REQUIRE(max.hasValue());
  CHECK(max.value().text == "\xF4\x8F\xBF\xBF");

  const std::vector<std::string> invalidPaths = {
      "/truncated", "/overlong", "/surrogate", "/lead", "/trailing", "/too-high"};
  for (const std::string &path : invalidPaths) {
    const auto invalid = runAwaitable(readEditableText(files, path));
    REQUIRE_FALSE(invalid.hasValue());
    REQUIRE(std::holds_alternative<InvalidUtf8Error>(invalid.error()));
    const InvalidUtf8Error &error = std::get<InvalidUtf8Error>(invalid.error());
    CHECK(error.path == path);
    CHECK(error.message() ==
          "file is not valid UTF-8. It was left unchanged because rewriting it as text would replace every byte that "
          "is not UTF-8 with U+FFFD; change it with a tool that preserves its bytes, or convert it to UTF-8 first");
  }

  const auto missing = runAwaitable(readEditableText(files, "/missing"));
  REQUIRE_FALSE(missing.hasValue());
  REQUIRE(std::holds_alternative<FileError>(missing.error()));
  REQUIRE(std::holds_alternative<NotFound>(std::get<FileError>(missing.error())));
  CHECK(std::get<NotFound>(std::get<FileError>(missing.error())).path == "/missing");

  const auto wrong = runAwaitable(readEditableText(files, "/wrong"));
  REQUIRE_FALSE(wrong.hasValue());
  REQUIRE(std::holds_alternative<FileError>(wrong.error()));
  const WrongKind &wrongKind = std::get<WrongKind>(std::get<FileError>(wrong.error()));
  CHECK(wrongKind.path == "/wrong");
  CHECK(wrongKind.actual == FileType::directory);
}

TEST_CASE("reads optional text only when the file exists", "[file-mutation]") {
  MemFiles mem;
  mem.content["/bom"] = bytes("\xEF\xBB\xBFhello");
  mem.readErrors["/dir"] = WrongKind{"/dir", FileType::directory};
  mem.readErrors["/failed"] = Failed{"/failed", Json{{"code", "EIO"}}, std::nullopt};
  const Files files = mem.files();

  const auto present = runAwaitable(readOptionalText(files, "/bom"));
  REQUIRE(present.hasValue());
  REQUIRE(present.value().has_value());
  CHECK(present.value()->bom);
  CHECK(present.value()->text == "hello");

  const auto missing = runAwaitable(readOptionalText(files, "/missing"));
  REQUIRE(missing.hasValue());
  CHECK_FALSE(missing.value().has_value());

  const auto wrong = runAwaitable(readOptionalText(files, "/dir"));
  REQUIRE_FALSE(wrong.hasValue());
  REQUIRE(std::holds_alternative<WrongKind>(wrong.error()));
  CHECK(std::get<WrongKind>(wrong.error()).path == "/dir");

  const auto failed = runAwaitable(readOptionalText(files, "/failed"));
  REQUIRE_FALSE(failed.hasValue());
  REQUIRE(std::holds_alternative<Failed>(failed.error()));
  CHECK(std::get<Failed>(failed.error()).path == "/failed");
}

TEST_CASE("syncs UTF-8 BOM bytes only when the file changes", "[file-mutation]") {
  MemFiles mem;
  mem.content["/plain"] = bytes("hello");
  mem.content["/bom"] = bytes("\xEF\xBB\xBFhello");
  mem.content["/multi"] = bytes("\xEF\xBB\xBF\xEF\xBB\xBFx");
  mem.writeErrors["/denied"] = Failed{"/denied", Json{{"message", "EACCES"}}, std::nullopt};
  mem.content["/denied"] = bytes("value");
  const Files files = mem.files();

  const auto added = runAwaitable(syncTextBom(files, "/plain", true));
  REQUIRE(added.hasValue());
  CHECK(added.value() == "hello");
  REQUIRE(mem.writes.size() == 1);
  CHECK(mem.writes[0].first == "/plain");
  CHECK(textOf(mem.writes[0].second) == "\xEF\xBB\xBFhello");

  // Already canonical: no write.
  const auto unchanged = runAwaitable(syncTextBom(files, "/plain", true));
  REQUIRE(unchanged.hasValue());
  CHECK(unchanged.value() == "hello");
  CHECK(mem.writes.size() == 1);

  // Removing an existing BOM writes the stripped text.
  const auto removed = runAwaitable(syncTextBom(files, "/bom", false));
  REQUIRE(removed.hasValue());
  CHECK(removed.value() == "hello");
  REQUIRE(mem.writes.size() == 2);
  CHECK(mem.writes[1].first == "/bom");
  CHECK(textOf(mem.writes[1].second) == "hello");

  // Already without BOM: no write.
  const auto stillPlain = runAwaitable(syncTextBom(files, "/bom", false));
  REQUIRE(stillPlain.hasValue());
  CHECK(stillPlain.value() == "hello");
  CHECK(mem.writes.size() == 2);

  // Repeated leading BOMs collapse to exactly one.
  const auto collapsed = runAwaitable(syncTextBom(files, "/multi", true));
  REQUIRE(collapsed.hasValue());
  CHECK(collapsed.value() == "x");
  REQUIRE(mem.writes.size() == 3);
  CHECK(textOf(mem.writes[2].second) == "\xEF\xBB\xBFx");

  const auto missing = runAwaitable(syncTextBom(files, "/missing", true));
  REQUIRE_FALSE(missing.hasValue());
  REQUIRE(std::holds_alternative<NotFound>(missing.error()));
  CHECK(mem.writes.size() == 3);

  const auto denied = runAwaitable(syncTextBom(files, "/denied", true));
  REQUIRE_FALSE(denied.hasValue());
  REQUIRE(std::holds_alternative<Failed>(denied.error()));
  CHECK(std::get<Failed>(denied.error()).path == "/denied");
  CHECK(mem.writes.size() == 3);
}
