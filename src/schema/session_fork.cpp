#include "schema/session_fork.hpp"

namespace lazycode::schema {

session_fork::Boundary Codec<session_fork::Boundary>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  const std::string messageID = fields.required<std::string>("messageID");
  if (!session_message::isValidID(messageID)) fields.fail("messageID", "expected a msg_ message id");
  if (type == "before") return session_fork::Before{messageID};
  if (type == "through") return session_fork::Through{messageID};
  fields.fail("type", "unknown fork boundary");
}

Json Codec<session_fork::Boundary>::encode(const session_fork::Boundary &value) {
  return std::visit(
      [](const auto &boundary) {
        using T = std::decay_t<decltype(boundary)>;
        return Json{{"type", std::is_same_v<T, session_fork::Before> ? "before" : "through"},
                    {"messageID", boundary.messageID}};
      },
      value);
}

}  // namespace lazycode::schema
