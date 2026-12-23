#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/location.hpp"
#include "schema/prompt.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::session_inbox {

enum class Delivery { steer, queue };
std::string_view toString(Delivery value);

struct UserPayload {
  prompt::Prompt prompt;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const UserPayload &) const = default;
};

// A UserPayload whose files may stay on the server.
struct MediaUserPayload {
  prompt::Prompt prompt;
  std::optional<std::vector<prompt::Attachment>> files;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const MediaUserPayload &) const = default;
};

struct SyntheticPayload {
  std::string text;
  std::optional<std::string> description;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const SyntheticPayload &) const = default;
};

struct CompactionPayload {
  bool operator==(const CompactionPayload &) const = default;
};

struct MovePayload {
  location::Ref location;
  project_id::ProjectID projectID;
  std::optional<std::string> subpath;

  bool operator==(const MovePayload &) const = default;
};

struct ItemUser {
  UserPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const ItemUser &) const = default;
};

struct ItemSynthetic {
  SyntheticPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const ItemSynthetic &) const = default;
};

struct ItemCompaction {
  CompactionPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const ItemCompaction &) const = default;
};

struct ItemMove {
  MovePayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const ItemMove &) const = default;
};

using Item = std::variant<ItemUser, ItemSynthetic, ItemCompaction, ItemMove>;

struct Enqueued {
  session_message::ID id;
  session_id::SessionID sessionID;
  struct Time {
    double created = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Enqueued &) const = default;
};

struct User {
  Enqueued enqueued;
  UserPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const User &) const = default;
};

struct MediaUser {
  Enqueued enqueued;
  MediaUserPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const MediaUser &) const = default;
};

struct Synthetic {
  Enqueued enqueued;
  SyntheticPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const Synthetic &) const = default;
};

struct Compaction {
  Enqueued enqueued;
  CompactionPayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const Compaction &) const = default;
};

struct Move {
  Enqueued enqueued;
  MovePayload payload;
  Delivery delivery = Delivery::steer;

  bool operator==(const Move &) const = default;
};

using Info = std::variant<User, Synthetic, Compaction, Move>;
using MediaInfo = std::variant<MediaUser, Synthetic, Compaction, Move>;

}  // namespace lazycode::schema::session_inbox

namespace lazycode::schema {

template <>
struct Codec<session_inbox::Delivery> {
  static session_inbox::Delivery decode(const Json &value);
  static Json encode(session_inbox::Delivery value);
};

template <>
struct Codec<session_inbox::UserPayload> {
  static session_inbox::UserPayload decode(const Json &value);
  static Json encode(const session_inbox::UserPayload &value);
};

template <>
struct Codec<session_inbox::MediaUserPayload> {
  static session_inbox::MediaUserPayload decode(const Json &value);
  static Json encode(const session_inbox::MediaUserPayload &value);
};

template <>
struct Codec<session_inbox::SyntheticPayload> {
  static session_inbox::SyntheticPayload decode(const Json &value);
  static Json encode(const session_inbox::SyntheticPayload &value);
};

template <>
struct Codec<session_inbox::MovePayload> {
  static session_inbox::MovePayload decode(const Json &value);
  static Json encode(const session_inbox::MovePayload &value);
};

template <>
struct Codec<session_inbox::Item> {
  static session_inbox::Item decode(const Json &value);
  static Json encode(const session_inbox::Item &value);
};

template <>
struct Codec<session_inbox::Info> {
  static session_inbox::Info decode(const Json &value);
  static Json encode(const session_inbox::Info &value);
};

template <>
struct Codec<session_inbox::MediaInfo> {
  static session_inbox::MediaInfo decode(const Json &value);
  static Json encode(const session_inbox::MediaInfo &value);
};

}  // namespace lazycode::schema
