#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::filesystem {

// A path is relative or absolute; the brands carry no extra runtime check.
using RelativePath = std::string;
using AbsolutePath = std::string;

namespace events {

const event::Definition &Changed();
const std::vector<event::Definition> &Definitions();

}  // namespace events

enum class EntryType { file, directory };
std::string_view toString(EntryType value);

struct Entry {
  RelativePath path;
  EntryType type = EntryType::file;

  bool operator==(const Entry &) const = default;
};

struct Submatch {
  std::string text;
  int64_t start = 0;
  int64_t end = 0;

  bool operator==(const Submatch &) const = default;
};

struct Match {
  Entry entry;
  int64_t line = 0;
  int64_t offset = 0;
  std::string text;
  std::vector<Submatch> submatches;

  bool operator==(const Match &) const = default;
};

struct FindInput {
  std::string query;
  std::optional<EntryType> type;
  std::optional<int64_t> limit;

  bool operator==(const FindInput &) const = default;
};

struct Write {
  AbsolutePath path;

  bool operator==(const Write &) const = default;
};

}  // namespace lazycode::schema::filesystem

namespace lazycode::schema {

template <>
struct Codec<filesystem::EntryType> {
  static filesystem::EntryType decode(const Json &value);
  static Json encode(filesystem::EntryType value);
};

template <>
struct Codec<filesystem::Entry> {
  static filesystem::Entry decode(const Json &value);
  static Json encode(const filesystem::Entry &value);
};

template <>
struct Codec<filesystem::Submatch> {
  static filesystem::Submatch decode(const Json &value);
  static Json encode(const filesystem::Submatch &value);
};

template <>
struct Codec<filesystem::Match> {
  static filesystem::Match decode(const Json &value);
  static Json encode(const filesystem::Match &value);
};

template <>
struct Codec<filesystem::FindInput> {
  static filesystem::FindInput decode(const Json &value);
  static Json encode(const filesystem::FindInput &value);
};

template <>
struct Codec<filesystem::Write> {
  static filesystem::Write decode(const Json &value);
  static Json encode(const filesystem::Write &value);
};

}  // namespace lazycode::schema
