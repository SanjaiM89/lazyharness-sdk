#include "schema/pty_ticket.hpp"

namespace lazycode::schema {

pty_ticket::ConnectToken Codec<pty_ticket::ConnectToken>::decode(const Json &value) {
  ObjectDecoder fields(value);
  pty_ticket::ConnectToken out;
  out.ticket = fields.required<std::string>("ticket");
  out.expires_in = fields.required<int64_t>("expires_in");
  if (out.expires_in <= 0) fields.fail("expires_in", "expected a positive integer");
  return out;
}

Json Codec<pty_ticket::ConnectToken>::encode(const pty_ticket::ConnectToken &value) {
  Json out = Json::object();
  out["ticket"] = value.ticket;
  out["expires_in"] = value.expires_in;
  return out;
}

}  // namespace lazycode::schema
