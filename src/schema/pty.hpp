#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::pty {

// A "pty_" prefixed pseudo-terminal identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();
// Returns id when given, otherwise a fresh ID.
ID ascending(std::optional<ID> id = std::nullopt);

enum class Status { running, exited };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

struct Info {
  ID id;
  std::string title;
  std::string command;
  std::vector<std::string> args;
  std::string cwd;
  Status status = Status::running;
  int64_t pid = 0;
  std::optional<int64_t> exitCode;

  bool operator==(const Info &) const = default;
};

struct CreateInput {
  std::optional<std::string> command;
  std::optional<std::vector<std::string>> args;
  std::optional<std::string> cwd;
  std::optional<std::string> title;
  std::optional<std::map<std::string, std::string>> env;

  bool operator==(const CreateInput &) const = default;
};

struct Size {
  int64_t rows = 0;
  int64_t cols = 0;

  bool operator==(const Size &) const = default;
};

struct UpdateInput {
  std::optional<std::string> title;
  std::optional<Size> size;

  bool operator==(const UpdateInput &) const = default;
};

namespace events {

const event::Definition &Created();
const event::Definition &Updated();
const event::Definition &Exited();
const event::Definition &Deleted();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::pty

namespace lazycode::schema {

template <>
struct Codec<pty::Status> {
  static pty::Status decode(const Json &value);
  static Json encode(pty::Status value);
};

template <>
struct Codec<pty::Info> {
  static pty::Info decode(const Json &value);
  static Json encode(const pty::Info &value);
};

template <>
struct Codec<pty::CreateInput> {
  static pty::CreateInput decode(const Json &value);
  static Json encode(const pty::CreateInput &value);
};

template <>
struct Codec<pty::UpdateInput> {
  static pty::UpdateInput decode(const Json &value);
  static Json encode(const pty::UpdateInput &value);
};

}  // namespace lazycode::schema
