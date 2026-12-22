#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::permission {

// A "per_" prefixed permission request identifier.
using ID = std::string;

bool isValidID(std::string_view value);

// "per_" plus a time-ordered identifier, unless an explicit id is given.
ID createID(std::optional<ID> id = std::nullopt);

enum class Effect { allow, deny, ask };
std::string_view toString(Effect value);
std::optional<Effect> effectFromString(std::string_view value);

enum class Reply { once, always, reject };
std::string_view toString(Reply value);
std::optional<Reply> replyFromString(std::string_view value);

struct Source {
  std::string messageID;
  std::string id;

  bool operator==(const Source &) const = default;
};

struct Request {
  ID id;
  session_id::SessionID sessionID;
  std::string action;
  std::vector<std::string> resources;
  std::optional<std::vector<std::string>> save;
  std::optional<std::map<std::string, Json>> metadata;
  std::optional<Source> source;
  std::optional<std::string> message;

  bool operator==(const Request &) const = default;
};

struct Rule {
  std::string action;
  std::string resource;
  Effect effect = Effect::ask;

  bool operator==(const Rule &) const = default;
};

using Ruleset = std::vector<Rule>;

namespace events {

const event::Definition &Asked();
const event::Definition &Replied();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::permission

namespace lazycode::schema {

template <>
struct Codec<permission::Effect> {
  static permission::Effect decode(const Json &value);
  static Json encode(permission::Effect value);
};

template <>
struct Codec<permission::Reply> {
  static permission::Reply decode(const Json &value);
  static Json encode(permission::Reply value);
};

template <>
struct Codec<permission::Source> {
  static permission::Source decode(const Json &value);
  static Json encode(const permission::Source &value);
};

template <>
struct Codec<permission::Request> {
  static permission::Request decode(const Json &value);
  static Json encode(const permission::Request &value);
};

template <>
struct Codec<permission::Rule> {
  static permission::Rule decode(const Json &value);
  static Json encode(const permission::Rule &value);
};

}  // namespace lazycode::schema
