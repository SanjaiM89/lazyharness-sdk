#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::permission_v1 {

// A "per" prefixed permission identifier.
using ID = std::string;

bool isValidID(std::string_view value);
// The given id, otherwise "per_" plus an ascending identifier.
ID ascending(std::optional<ID> id = std::nullopt);

enum class Action { allow, deny, ask };
std::string_view toString(Action value);

struct Rule {
  std::string permission;
  std::string pattern;
  Action action = Action::ask;

  bool operator==(const Rule &) const = default;
};

using Ruleset = std::vector<Rule>;

struct Tool {
  std::string messageID;
  std::string callID;

  bool operator==(const Tool &) const = default;
};

struct Request {
  ID id;
  std::string sessionID;
  std::string permission;
  std::vector<std::string> patterns;
  std::map<std::string, Json> metadata;
  std::vector<std::string> always;
  std::optional<Tool> tool;

  bool operator==(const Request &) const = default;
};

enum class Reply { once, always, reject };
std::string_view toString(Reply value);

struct ReplyBody {
  Reply reply = Reply::once;
  std::optional<std::string> message;

  bool operator==(const ReplyBody &) const = default;
};

struct Approval {
  std::string projectID;
  std::vector<std::string> patterns;

  bool operator==(const Approval &) const = default;
};

struct AskInput {
  std::optional<ID> id;
  std::string sessionID;
  std::string permission;
  std::vector<std::string> patterns;
  std::map<std::string, Json> metadata;
  std::vector<std::string> always;
  std::optional<Tool> tool;
  Ruleset ruleset;

  bool operator==(const AskInput &) const = default;
};

struct ReplyInput {
  ID requestID;
  Reply reply = Reply::once;
  std::optional<std::string> message;

  bool operator==(const ReplyInput &) const = default;
};

namespace events {

const event::Definition &Asked();
const event::Definition &Replied();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::permission_v1

namespace lazycode::schema {

template <>
struct Codec<permission_v1::Action> {
  static permission_v1::Action decode(const Json &value);
  static Json encode(permission_v1::Action value);
};

template <>
struct Codec<permission_v1::Rule> {
  static permission_v1::Rule decode(const Json &value);
  static Json encode(const permission_v1::Rule &value);
};

template <>
struct Codec<permission_v1::Tool> {
  static permission_v1::Tool decode(const Json &value);
  static Json encode(const permission_v1::Tool &value);
};

template <>
struct Codec<permission_v1::Request> {
  static permission_v1::Request decode(const Json &value);
  static Json encode(const permission_v1::Request &value);
};

template <>
struct Codec<permission_v1::Reply> {
  static permission_v1::Reply decode(const Json &value);
  static Json encode(permission_v1::Reply value);
};

template <>
struct Codec<permission_v1::ReplyBody> {
  static permission_v1::ReplyBody decode(const Json &value);
  static Json encode(const permission_v1::ReplyBody &value);
};

template <>
struct Codec<permission_v1::Approval> {
  static permission_v1::Approval decode(const Json &value);
  static Json encode(const permission_v1::Approval &value);
};

template <>
struct Codec<permission_v1::AskInput> {
  static permission_v1::AskInput decode(const Json &value);
  static Json encode(const permission_v1::AskInput &value);
};

template <>
struct Codec<permission_v1::ReplyInput> {
  static permission_v1::ReplyInput decode(const Json &value);
  static Json encode(const permission_v1::ReplyInput &value);
};

}  // namespace lazycode::schema
