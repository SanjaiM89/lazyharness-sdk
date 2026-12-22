#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/connection.hpp"
#include "schema/event.hpp"
#include "schema/form.hpp"
#include "schema/integration_id.hpp"

namespace lazycode::schema::integration {

using ID = integration_id::IntegrationID;
using MethodID = integration_id::IntegrationMethodID;
using Metadata = std::map<std::string, Json>;

struct OAuthMethod {
  MethodID id;
  std::string label;
  std::optional<form::Fields> form;

  bool operator==(const OAuthMethod &) const = default;
};

struct CommandMethod {
  MethodID id;
  std::string label;
  std::vector<std::string> command;

  bool operator==(const CommandMethod &) const = default;
};

struct KeyMethod {
  std::optional<std::string> label;
  std::optional<form::Fields> form;

  bool operator==(const KeyMethod &) const = default;
};

struct ExternalMethod {
  MethodID id;
  std::string label;
  std::optional<form::Fields> form;

  bool operator==(const ExternalMethod &) const = default;
};

struct EnvMethod {
  std::vector<std::string> names;

  bool operator==(const EnvMethod &) const = default;
};

using Method = std::variant<OAuthMethod, CommandMethod, KeyMethod, ExternalMethod, EnvMethod>;

struct Ref {
  ID id;
  std::string name;
  std::optional<Metadata> metadata;

  bool operator==(const Ref &) const = default;
};

struct Info {
  ID id;
  std::string name;
  std::optional<Metadata> metadata;
  std::vector<Method> methods;
  std::vector<connection::Info> connections;
  struct Experimental {
    std::optional<connection::Status> status;
  };
  std::optional<Experimental> experimental;

  bool operator==(const Info &) const = default;
};

using AttemptID = std::string;
AttemptID createAttemptID();

struct AttemptTime {
  double created = 0;
  double expires = 0;

  bool operator==(const AttemptTime &) const = default;
};

struct Attempt {
  AttemptID attemptID;
  std::string url;
  std::string instructions;
  std::string mode;  // "auto" | "code"
  std::optional<bool> paste;
  std::optional<std::string> notice;
  AttemptTime time;

  bool operator==(const Attempt &) const = default;
};

struct AttemptPending {
  AttemptTime time;
  bool operator==(const AttemptPending &) const = default;
};
struct AttemptComplete {
  AttemptTime time;
  bool operator==(const AttemptComplete &) const = default;
};
struct AttemptFailed {
  std::string message;
  AttemptTime time;
  bool operator==(const AttemptFailed &) const = default;
};
struct AttemptExpired {
  AttemptTime time;
  bool operator==(const AttemptExpired &) const = default;
};

using AttemptStatus = std::variant<AttemptPending, AttemptComplete, AttemptFailed, AttemptExpired>;

struct CommandAttempt {
  AttemptID attemptID;
  AttemptTime time;

  bool operator==(const CommandAttempt &) const = default;
};

struct CommandAttemptPending {
  std::optional<std::string> message;
  AttemptTime time;
  bool operator==(const CommandAttemptPending &) const = default;
};
struct CommandAttemptComplete {
  AttemptTime time;
  bool operator==(const CommandAttemptComplete &) const = default;
};
struct CommandAttemptFailed {
  std::string message;
  AttemptTime time;
  bool operator==(const CommandAttemptFailed &) const = default;
};
struct CommandAttemptExpired {
  AttemptTime time;
  bool operator==(const CommandAttemptExpired &) const = default;
};

using CommandAttemptStatus =
    std::variant<CommandAttemptPending, CommandAttemptComplete, CommandAttemptFailed, CommandAttemptExpired>;

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::integration

namespace lazycode::schema {

template <>
struct Codec<integration::AttemptTime> {
  static integration::AttemptTime decode(const Json &value);
  static Json encode(const integration::AttemptTime &value);
};

template <>
struct Codec<integration::OAuthMethod> {
  static integration::OAuthMethod decode(const Json &value);
  static Json encode(const integration::OAuthMethod &value);
};

template <>
struct Codec<integration::CommandMethod> {
  static integration::CommandMethod decode(const Json &value);
  static Json encode(const integration::CommandMethod &value);
};

template <>
struct Codec<integration::KeyMethod> {
  static integration::KeyMethod decode(const Json &value);
  static Json encode(const integration::KeyMethod &value);
};

template <>
struct Codec<integration::ExternalMethod> {
  static integration::ExternalMethod decode(const Json &value);
  static Json encode(const integration::ExternalMethod &value);
};

template <>
struct Codec<integration::EnvMethod> {
  static integration::EnvMethod decode(const Json &value);
  static Json encode(const integration::EnvMethod &value);
};

template <>
struct Codec<integration::Method> {
  static integration::Method decode(const Json &value);
  static Json encode(const integration::Method &value);
};

template <>
struct Codec<integration::Info> {
  static integration::Info decode(const Json &value);
  static Json encode(const integration::Info &value);
};

template <>
struct Codec<integration::Attempt> {
  static integration::Attempt decode(const Json &value);
  static Json encode(const integration::Attempt &value);
};

template <>
struct Codec<integration::AttemptStatus> {
  static integration::AttemptStatus decode(const Json &value);
  static Json encode(const integration::AttemptStatus &value);
};

template <>
struct Codec<integration::CommandAttempt> {
  static integration::CommandAttempt decode(const Json &value);
  static Json encode(const integration::CommandAttempt &value);
};

template <>
struct Codec<integration::CommandAttemptStatus> {
  static integration::CommandAttemptStatus decode(const Json &value);
  static Json encode(const integration::CommandAttemptStatus &value);
};

template <>
struct Codec<integration::Ref> {
  static integration::Ref decode(const Json &value);
  static Json encode(const integration::Ref &value);
};

}  // namespace lazycode::schema
