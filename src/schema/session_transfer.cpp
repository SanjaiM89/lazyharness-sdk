#include "schema/session_transfer.hpp"

namespace lazycode::schema {

session_transfer::Data Codec<session_transfer::Data>::decode(const Json &value) {
  ObjectDecoder fields(value);
  session_transfer::Data out;
  out.info = fields.required<session::Info>("info");
  out.messages = fields.required<std::vector<session_message::Info>>("messages");
  return out;
}

Json Codec<session_transfer::Data>::encode(const session_transfer::Data &value) {
  return Json{{"info", encodeValue(value.info)}, {"messages", encodeValue(value.messages)}};
}

}  // namespace lazycode::schema
