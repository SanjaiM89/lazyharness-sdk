#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/pty.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::persistent_pty {

struct Size {
  int64_t cols = 0;
  int64_t rows = 0;

  bool operator==(const Size &) const = default;
};

struct Output {
  int64_t head = 0;
  int64_t tail = 0;

  bool operator==(const Output &) const = default;
};

struct Info {
  pty::Info base;
  session_id::SessionID sessionID;
  // NullOr fields: the key is always present, null when unset.
  std::optional<std::string> userTitle;
  std::optional<std::string> foregroundProcess;
  Size size;
  Output output;

  bool operator==(const Info &) const = default;
};

struct Handoff {
  std::string directory;
  std::string instanceID;
  std::string ticket;
  double expiresAt = 0;

  bool operator==(const Handoff &) const = default;
};

struct CreateInput {
  std::optional<std::string> command;
  std::vector<std::string> args;
  std::optional<std::string> cwd;
  std::string title;
  std::map<std::string, std::string> env;
  std::optional<Size> size;

  bool operator==(const CreateInput &) const = default;
};

struct UpdateInput {
  std::optional<std::string> attachmentID;
  std::optional<Size> size;
  // optionalKey of NullOr: absent, explicit null, or a title.
  std::optional<std::optional<std::string>> title;

  bool operator==(const UpdateInput &) const = default;
};

struct Cursor {
  int64_t x = 0;
  int64_t y = 0;

  bool operator==(const Cursor &) const = default;
};

// Schema.Uint8Array: a JSON array of byte values.
using Bytes = std::vector<uint8_t>;

struct Snapshot {
  Info info;
  std::string text;
  Bytes checkpoint;
  Cursor cursor;

  bool operator==(const Snapshot &) const = default;
};

// PositiveInt capped at 65535.
using ReadLines = int64_t;
bool isValidReadLines(int64_t value);

struct ReadResult {
  pty::ID ptyID;
  std::string title;
  std::string cwd;
  std::optional<std::string> foregroundProcess;
  struct Screen {
    std::string text;
    int64_t cols = 0;
    int64_t rows = 0;
    Cursor cursor;

    bool operator==(const Screen &) const = default;
  } screen;

  bool operator==(const ReadResult &) const = default;
};

namespace events {

const event::Definition &Added();
const event::Definition &Removed();
const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::persistent_pty

namespace lazycode::schema {

template <>
struct Codec<persistent_pty::Size> {
  static persistent_pty::Size decode(const Json &value);
  static Json encode(const persistent_pty::Size &value);
};

template <>
struct Codec<persistent_pty::Info> {
  static persistent_pty::Info decode(const Json &value);
  static Json encode(const persistent_pty::Info &value);
};

template <>
struct Codec<persistent_pty::Handoff> {
  static persistent_pty::Handoff decode(const Json &value);
  static Json encode(const persistent_pty::Handoff &value);
};

template <>
struct Codec<persistent_pty::CreateInput> {
  static persistent_pty::CreateInput decode(const Json &value);
  static Json encode(const persistent_pty::CreateInput &value);
};

template <>
struct Codec<persistent_pty::UpdateInput> {
  static persistent_pty::UpdateInput decode(const Json &value);
  static Json encode(const persistent_pty::UpdateInput &value);
};

template <>
struct Codec<persistent_pty::Cursor> {
  static persistent_pty::Cursor decode(const Json &value);
  static Json encode(const persistent_pty::Cursor &value);
};

template <>
struct Codec<persistent_pty::Bytes> {
  static persistent_pty::Bytes decode(const Json &value);
  static Json encode(const persistent_pty::Bytes &value);
};

template <>
struct Codec<persistent_pty::Snapshot> {
  static persistent_pty::Snapshot decode(const Json &value);
  static Json encode(const persistent_pty::Snapshot &value);
};

template <>
struct Codec<persistent_pty::ReadResult> {
  static persistent_pty::ReadResult decode(const Json &value);
  static Json encode(const persistent_pty::ReadResult &value);
};

}  // namespace lazycode::schema
