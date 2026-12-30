#pragma once

#include <asio.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/environment_files.hpp"
#include "util/bom.hpp"
#include "util/result.hpp"

namespace lazycode::schema::file_mutation {

// Raised when an editable text read encounters bytes that are not valid UTF-8.
struct InvalidUtf8Error {
  static constexpr std::string_view tag = "FileMutation.InvalidUtf8Error";

  std::string path;

  std::string message() const;

  bool operator==(const InvalidUtf8Error &) const = default;
};

using TextResult = Result<util::bom::Split, environment::FileError>;
using EditableTextError = std::variant<InvalidUtf8Error, environment::FileError>;
using EditableTextResult = Result<util::bom::Split, EditableTextError>;
using OptionalTextResult = Result<std::optional<util::bom::Split>, environment::FileError>;
using TextBomResult = Result<std::string, environment::FileError>;

// Reads a file and decodes its bytes, stripping a leading UTF-8 BOM.
asio::awaitable<TextResult> readText(const environment::Files &files, const std::string &target);

// Reads text that will be rewritten: invalid UTF-8 is refused instead of
// being decoded with replacement characters.
asio::awaitable<EditableTextResult> readEditableText(const environment::Files &files, const std::string &target);

// Reads text when the file exists; Environment.NotFound becomes nullopt.
asio::awaitable<OptionalTextResult> readOptionalText(const environment::Files &files, const std::string &target);

// Ensures the file carries a UTF-8 BOM exactly when `bom` is true, writing
// only when the bytes change, and returns the decoded text without the BOM.
asio::awaitable<TextBomResult> syncTextBom(const environment::Files &files, const std::string &target, bool bom);

}  // namespace lazycode::schema::file_mutation
