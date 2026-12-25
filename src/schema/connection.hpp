#pragma once

#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::connection {

// Runtime problem an integration reported for a connection. needs_auth asks
// the user to sign in again.
struct Status {
  std::string status;  // "needs_auth"
  std::string message;
  std::optional<std::string> url;

  bool operator==(const Status &) const = default;
};

enum class Method { key, oauth, external };
std::string_view toString(Method method);

struct Experimental {
  std::optional<std::string> identity;

  bool operator==(const Experimental &) const = default;
};

struct CredentialInfo {
  std::string id;
  std::string label;
  Method method = Method::key;
  std::optional<Status> status;
  std::optional<Experimental> experimental;

  bool operator==(const CredentialInfo &) const = default;
};

struct EnvInfo {
  std::string name;
  std::optional<Status> status;

  bool operator==(const EnvInfo &) const = default;
};

using Info = std::variant<CredentialInfo, EnvInfo>;

// Identity of an access choice; labels and refreshed token values do not
// identify a new connection.
std::optional<std::string> key(const Info &connection);
std::optional<std::string> key(const CredentialInfo &connection);
std::optional<std::string> key(const EnvInfo &connection);
std::optional<std::string> key(const std::optional<Info> &connection);

}  // namespace lazycode::schema::connection

namespace lazycode::schema {

template <>
struct Codec<connection::Status> {
  static connection::Status decode(const Json &value);
  static Json encode(const connection::Status &value);
};

template <>
struct Codec<connection::Experimental> {
  static connection::Experimental decode(const Json &value);
  static Json encode(const connection::Experimental &value);
};

template <>
struct Codec<connection::CredentialInfo> {
  static connection::CredentialInfo decode(const Json &value);
  static Json encode(const connection::CredentialInfo &value);
};

template <>
struct Codec<connection::EnvInfo> {
  static connection::EnvInfo decode(const Json &value);
  static Json encode(const connection::EnvInfo &value);
};

template <>
struct Codec<connection::Info> {
  static connection::Info decode(const Json &value);
  static Json encode(const connection::Info &value);
};

}  // namespace lazycode::schema
