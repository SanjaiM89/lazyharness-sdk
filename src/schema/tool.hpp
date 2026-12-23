#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::tool {

// Free-form JSON metadata attached to a tool call or its result.
using Metadata = std::map<std::string, Json>;
using CallID = std::string;

// --- freeform input encoding ------------------------------------------------

enum class FreeformFormat { text, regex, lark };
std::string_view toString(FreeformFormat format);

// Optional wire encoding of a tool's single required string field. Execution
// still receives the object; `field` names that required string field so the
// tool can have other parameters.
struct FreeformText {
  std::optional<std::string> field;

  bool operator==(const FreeformText &) const = default;
};

struct FreeformRegex {
  std::string pattern;
  std::optional<std::string> field;

  bool operator==(const FreeformRegex &) const = default;
};

struct FreeformLark {
  std::string grammar;
  std::optional<std::string> field;

  bool operator==(const FreeformLark &) const = default;
};

using Freeform = std::variant<FreeformText, FreeformRegex, FreeformLark>;
FreeformFormat format(const Freeform &value);

// --- content ----------------------------------------------------------------

struct TextContent {
  std::string text;

  bool operator==(const TextContent &) const = default;
};

struct FileContent {
  std::string uri;
  std::string mime;
  std::optional<std::string> name;

  bool operator==(const FileContent &) const = default;
};

using Content = std::variant<TextContent, FileContent>;

// --- errors -----------------------------------------------------------------

struct RegistrationError {
  static constexpr std::string_view type = "Tool.RegistrationError";

  std::string name;
  std::string message;

  bool operator==(const RegistrationError &) const = default;
};

struct Error {
  static constexpr std::string_view type = "Tool.Error";

  std::string message;
  // A defect: an arbitrary thrown value, not a modelled error.
  std::optional<Json> error;
  std::optional<Metadata> metadata;

  bool operator==(const Error &) const = default;
};

// --- result -----------------------------------------------------------------

struct Result {
  std::optional<Json> output;
  std::optional<std::variant<std::string, std::vector<Content>>> content;
  std::optional<Metadata> metadata;

  bool operator==(const Result &) const = default;
};

}  // namespace lazycode::schema::tool

namespace lazycode::schema {

template <>
struct Codec<tool::FreeformFormat> {
  static tool::FreeformFormat decode(const Json &value);
  static Json encode(tool::FreeformFormat value);
};

template <>
struct Codec<tool::Freeform> {
  static tool::Freeform decode(const Json &value);
  static Json encode(const tool::Freeform &value);
};

template <>
struct Codec<tool::TextContent> {
  static tool::TextContent decode(const Json &value);
  static Json encode(const tool::TextContent &value);
};

template <>
struct Codec<tool::FileContent> {
  static tool::FileContent decode(const Json &value);
  static Json encode(const tool::FileContent &value);
};

template <>
struct Codec<tool::Content> {
  static tool::Content decode(const Json &value);
  static Json encode(const tool::Content &value);
};

template <>
struct Codec<tool::RegistrationError> {
  static tool::RegistrationError decode(const Json &value);
  static Json encode(const tool::RegistrationError &value);
};

template <>
struct Codec<tool::Error> {
  static tool::Error decode(const Json &value);
  static Json encode(const tool::Error &value);
};

}  // namespace lazycode::schema
