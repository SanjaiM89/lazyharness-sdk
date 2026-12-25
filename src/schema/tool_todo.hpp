#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::tool_todo {

inline constexpr std::string_view name = "todowrite";
inline constexpr bool codemode = false;

const std::string &description();

enum class Status { pending, in_progress, completed, cancelled };
std::string_view toString(Status status);
std::optional<Status> statusFromString(std::string_view value);

struct Info {
  std::string content;
  Status status = Status::pending;

  bool operator==(const Info &) const = default;
};

struct Input {
  std::vector<Info> todos;

  bool operator==(const Input &) const = default;
};

struct Output {
  std::vector<Info> todos;

  bool operator==(const Output &) const = default;
};

// The model-visible JSON Schema for Input.
const Json &inputSchema();

std::string summarize(const std::vector<Info> &todos);

// The successful execution result before projection.
struct Execution {
  Output output;
  std::string content;
  Json metadata;

  bool operator==(const Execution &) const = default;
};

Execution execute(const Input &input);

}  // namespace lazycode::schema::tool_todo

namespace lazycode::schema {

template <>
struct Codec<tool_todo::Status> {
  static tool_todo::Status decode(const Json &value);
  static Json encode(tool_todo::Status value);
};

template <>
struct Codec<tool_todo::Info> {
  static tool_todo::Info decode(const Json &value);
  static Json encode(const tool_todo::Info &value);
};

template <>
struct Codec<tool_todo::Input> {
  static tool_todo::Input decode(const Json &value);
  static Json encode(const tool_todo::Input &value);
};

template <>
struct Codec<tool_todo::Output> {
  static tool_todo::Output decode(const Json &value);
  static Json encode(const tool_todo::Output &value);
};

}  // namespace lazycode::schema
