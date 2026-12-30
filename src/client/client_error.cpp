#include "client/client_error.hpp"

namespace lazycode::client::client_error {

std::string_view toString(Reason value) {
  switch (value) {
    case Reason::transport: return "Transport";
    case Reason::unexpectedStatus: return "UnexpectedStatus";
    case Reason::unsupportedContentType: return "UnsupportedContentType";
    case Reason::malformedResponse: return "MalformedResponse";
    case Reason::sseEventTooLarge: return "SseEventTooLarge";
  }
  return "Transport";
}

std::optional<Reason> reasonFromString(std::string_view value) {
  if (value == "Transport") return Reason::transport;
  if (value == "UnexpectedStatus") return Reason::unexpectedStatus;
  if (value == "UnsupportedContentType") return Reason::unsupportedContentType;
  if (value == "MalformedResponse") return Reason::malformedResponse;
  if (value == "SseEventTooLarge") return Reason::sseEventTooLarge;
  return std::nullopt;
}

PromiseError::PromiseError(Reason inputReason, Options options)
    : reason(inputReason), cause(std::move(options.cause)) {
  std::optional<std::string> detail;
  if (options.detail)
    detail = options.detail;
  else if (cause && cause->message)
    detail = cause->message;

  const std::string_view label = toString(reason);
  if (detail && !detail->empty()) {
    message.reserve(label.size() + 2 + detail->size());
    message.append(label);
    message.append(": ");
    message.append(*detail);
  } else {
    message.assign(label);
  }
}

}  // namespace lazycode::client::client_error

namespace lazycode::schema {

using lazycode::client::client_error::TaggedError;

TaggedError Codec<TaggedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string title = fields.required<std::string>("_tag");
  if (title != TaggedError::tag) fields.fail("_tag", "expected \"" + std::string(TaggedError::tag) + "\"");
  TaggedError out;
  out.cause = fields.required<Json>("cause");
  return out;
}

Json Codec<TaggedError>::encode(const TaggedError &value) {
  Json out = Json::object();
  out["_tag"] = TaggedError::tag;
  out["cause"] = value.cause;
  return out;
}

}  // namespace lazycode::schema
