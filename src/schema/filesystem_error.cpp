#include "schema/filesystem_error.hpp"

namespace lazycode::schema {

filesystem_error::UnavailableError Codec<filesystem_error::UnavailableError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != filesystem_error::UnavailableError::type) {
    fields.fail("_tag", "expected FileSystem.UnavailableError");
  }
  filesystem_error::UnavailableError out;
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<filesystem_error::UnavailableError>::encode(const filesystem_error::UnavailableError &value) {
  Json out = Json::object();
  out["_tag"] = filesystem_error::UnavailableError::type;
  out["message"] = value.message;
  return out;
}

}  // namespace lazycode::schema
