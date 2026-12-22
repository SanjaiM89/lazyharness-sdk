#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::tool {

// Freeform tool input formats. The full Tool contract (context, execution,
// durability) lives in the tool runtime, not in this schema package slice.
enum class FreeformFormat { text, regex, lark };
std::string_view toString(FreeformFormat format);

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

}  // namespace lazycode::schema::tool

namespace lazycode::schema {

template <>
struct Codec<tool::FreeformFormat> {
  static tool::FreeformFormat decode(const Json &value);
  static Json encode(tool::FreeformFormat value);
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

}  // namespace lazycode::schema
