#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/blob_store.hpp"
#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::session_asset {

enum class Type { image, video, audio, document };
std::string_view toString(Type value);

enum class Source { user, tool, generated, reply, written };
std::string_view toString(Source value);

struct Info {
  // Stable for the same message and slot.
  std::string id;
  session_id::SessionID sessionID;
  session_message::ID messageID;
  // The tool call that produced it.
  std::optional<std::string> callID;
  Source source = Source::user;
  Type type = Type::image;
  std::string mime;
  std::optional<std::string> name;
  // The same for every appearance of one file.
  std::string key;
  std::optional<blob_store::ID> blobID;
  // The file's absolute path in its environment.
  std::optional<std::string> path;
  std::optional<std::string> environmentID;
  std::optional<double> bytes;
  std::optional<blob_store::Size> size;
  std::optional<double> durationMs;
  // How a reply named the file, as written.
  std::optional<std::string> text;
  struct Time {
    double created = 0;
    double updated = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Info &) const = default;
};

enum class Order { asc, desc };
std::string_view toString(Order value);

struct Counts {
  double image = 0;
  double video = 0;
  double audio = 0;
  double document = 0;

  bool operator==(const Counts &) const = default;
};

// ^\d+\.\d+$
using ListCursor = std::string;
bool isValidListCursor(std::string_view value);

struct ListInput {
  std::optional<std::vector<Type>> type;
  std::optional<Order> order;
  std::optional<bool> counts;
  std::optional<Source> source;
  std::optional<session_message::ID> messageID;
  std::optional<bool> distinct;
  std::optional<int64_t> limit;
  std::optional<ListCursor> cursor;
};

namespace events {

const event::Definition &Added();
const event::Definition &Updated();
const event::Definition &Removed();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::session_asset

namespace lazycode::schema {

template <>
struct Codec<session_asset::Type> {
  static session_asset::Type decode(const Json &value);
  static Json encode(session_asset::Type value);
};

template <>
struct Codec<session_asset::Source> {
  static session_asset::Source decode(const Json &value);
  static Json encode(session_asset::Source value);
};

template <>
struct Codec<session_asset::Info> {
  static session_asset::Info decode(const Json &value);
  static Json encode(const session_asset::Info &value);
};

template <>
struct Codec<session_asset::Order> {
  static session_asset::Order decode(const Json &value);
  static Json encode(session_asset::Order value);
};

template <>
struct Codec<session_asset::Counts> {
  static session_asset::Counts decode(const Json &value);
  static Json encode(const session_asset::Counts &value);
};

}  // namespace lazycode::schema
