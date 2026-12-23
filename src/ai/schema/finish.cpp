#include "ai/schema/finish.hpp"

namespace lazycode::ai::schema {

namespace {

FinishReason finishReason(const lazycode::schema::Json &value) {
  const std::string text = lazycode::schema::Codec<std::string>::decode(value);
  const auto reason = lazycode::schema::llm::finishReasonFromString(text);
  if (!reason) lazycode::schema::detail::mismatch("a finish reason", value);
  return *reason;
}

}  // namespace

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

using lazycode::ai::schema::FinishDetails;
using lazycode::ai::schema::PartialResponse;

FinishDetails Codec<FinishDetails>::decode(const Json &value) {
  ObjectDecoder fields(value);
  FinishDetails out;
  out.reason = ai::schema::finishReason(fields.required<Json>("reason"));
  out.detail = fields.optional<std::string>("detail");
  out.raw = fields.optional<std::string>("raw");
  return out;
}

Json Codec<FinishDetails>::encode(const FinishDetails &value) {
  Json out = Json::object();
  put(out, "reason", std::string(llm::toString(value.reason)));
  put(out, "detail", value.detail);
  put(out, "raw", value.raw);
  return out;
}

PartialResponse Codec<PartialResponse>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return PartialResponse{fields.required<std::string>("text")};
}

Json Codec<PartialResponse>::encode(const PartialResponse &value) {
  Json out = Json::object();
  put(out, "text", value.text);
  return out;
}

}  // namespace lazycode::schema
