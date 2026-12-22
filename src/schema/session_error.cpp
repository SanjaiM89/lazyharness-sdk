#include "schema/session_error.hpp"

namespace lazycode::schema {

session_error::Error Codec<session_error::Error>::decode(const Json &value) {
  ObjectDecoder fields(value);
  session_error::Error out;
  out.type = fields.required<std::string>("type");
  out.message = fields.required<std::string>("message");
  out.status = fields.optional<int64_t>("status");
  if (out.status && (*out.status < 100 || *out.status > 599)) fields.fail("status", "expected an HTTP status");
  if (fields.has("response")) {
    ObjectDecoder responseFields(fields.value().at("response"));
    session_error::Error::Response response;
    response.body = responseFields.required<std::string>("body");
    out.response = std::move(response);
  }
  out.retryAfterMs = fields.optional<int64_t>("retryAfterMs");
  if (out.retryAfterMs && *out.retryAfterMs < 0) fields.fail("retryAfterMs", "expected a non-negative integer");
  return out;
}

Json Codec<session_error::Error>::encode(const session_error::Error &value) {
  Json out = Json::object();
  out["type"] = value.type;
  out["message"] = value.message;
  put(out, "status", value.status);
  if (value.response) out["response"] = Json{{"body", value.response->body}};
  put(out, "retryAfterMs", value.retryAfterMs);
  return out;
}

}  // namespace lazycode::schema
