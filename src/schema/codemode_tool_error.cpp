#include "schema/codemode_tool_error.hpp"

namespace lazycode::schema::codemode {

ToolError toolError(std::string message) { return ToolError{.message = std::move(message), .cause = std::nullopt}; }

ToolError toolError(std::string message, Json cause) {
  return ToolError{.message = std::move(message), .cause = std::move(cause)};
}

}  // namespace lazycode::schema::codemode

namespace lazycode::schema {
namespace cm = codemode;

cm::ToolError Codec<cm::ToolError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != cm::ToolError::type) fields.fail("_tag", "expected ToolError");
  cm::ToolError out;
  out.message = fields.required<std::string>("message");
  // A cause may be any value, including null.
  if (fields.has("cause")) out.cause = fields.value()["cause"];
  return out;
}

Json Codec<cm::ToolError>::encode(const cm::ToolError &value) {
  Json out = Json::object();
  out["_tag"] = cm::ToolError::type;
  out["message"] = value.message;
  if (value.cause) out["cause"] = *value.cause;
  return out;
}

}  // namespace lazycode::schema
