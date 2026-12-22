#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config::identity {

enum class Token { access, id };
std::string_view toString(Token value);

struct Oidc {
  std::string name;
  std::string issuer;
  std::string client_id;
  std::optional<std::string> client_secret;
  std::optional<std::string> scope;
  std::optional<Token> token;
  std::optional<int64_t> callback_port;
  std::optional<std::string> redirect_uri;

  bool operator==(const Oidc &) const = default;
};

struct Command {
  std::string name;
  std::vector<std::string> command;

  bool operator==(const Command &) const = default;
};

using Info = std::variant<Oidc, Command>;

}  // namespace lazycode::schema::config::identity

namespace lazycode::schema {

template <>
struct Codec<config::identity::Token> {
  static config::identity::Token decode(const Json &value);
  static Json encode(config::identity::Token value);
};

template <>
struct Codec<config::identity::Info> {
  static config::identity::Info decode(const Json &value);
  static Json encode(const config::identity::Info &value);
};

}  // namespace lazycode::schema
