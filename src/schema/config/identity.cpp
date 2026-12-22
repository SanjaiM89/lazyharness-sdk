#include "schema/config/identity.hpp"

namespace lazycode::schema::config::identity {

std::string_view toString(Token value) { return value == Token::access ? "access" : "id"; }

}  // namespace lazycode::schema::config::identity

namespace lazycode::schema {
namespace cfg_identity = config::identity;

cfg_identity::Token Codec<cfg_identity::Token>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "access") return cfg_identity::Token::access;
  if (text == "id") return cfg_identity::Token::id;
  detail::mismatch("a token kind", value);
}

Json Codec<cfg_identity::Token>::encode(cfg_identity::Token value) {
  return std::string(cfg_identity::toString(value));
}

cfg_identity::Info Codec<cfg_identity::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "oidc") {
    cfg_identity::Oidc out;
    out.name = fields.required<std::string>("name");
    out.issuer = fields.required<std::string>("issuer");
    out.client_id = fields.required<std::string>("client_id");
    out.client_secret = fields.optional<std::string>("client_secret");
    out.scope = fields.optional<std::string>("scope");
    out.token = fields.optional<cfg_identity::Token>("token");
    out.callback_port = fields.optional<int64_t>("callback_port");
    if (out.callback_port && (*out.callback_port < 1 || *out.callback_port > 65535))
      fields.fail("callback_port", "expected a port");
    out.redirect_uri = fields.optional<std::string>("redirect_uri");
    return out;
  }
  if (type == "command") {
    cfg_identity::Command out;
    out.name = fields.required<std::string>("name");
    out.command = fields.required<std::vector<std::string>>("command");
    return out;
  }
  fields.fail("type", "unknown identity type");
}

Json Codec<cfg_identity::Info>::encode(const cfg_identity::Info &value) {
  return std::visit(
      [](const auto &identity) {
        using T = std::decay_t<decltype(identity)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, cfg_identity::Oidc>) {
          out["type"] = "oidc";
          out["name"] = identity.name;
          out["issuer"] = identity.issuer;
          out["client_id"] = identity.client_id;
          put(out, "client_secret", identity.client_secret);
          put(out, "scope", identity.scope);
          put(out, "token", identity.token);
          put(out, "callback_port", identity.callback_port);
          put(out, "redirect_uri", identity.redirect_uri);
        } else {
          out["type"] = "command";
          out["name"] = identity.name;
          out["command"] = identity.command;
        }
        return out;
      },
      value);
}

}  // namespace lazycode::schema
