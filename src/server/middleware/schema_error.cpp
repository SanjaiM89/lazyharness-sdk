#include "server/middleware/schema_error.hpp"

#include <string>
#include <utility>

#include "util/js_text.hpp"
#include "util/uuid.hpp"

namespace lazycode::server::middleware::schema_error {
namespace {

std::string makeRef() { return "err_" + util::uuid().substr(0, 8); }

std::string resolvedRef(const RefFactory &factory) { return factory ? factory() : makeRef(); }

}  // namespace

std::string truncateReason(std::string_view reason) {
  const std::size_t length = util::jsLength(reason);
  if (length <= REASON_LIMIT) return std::string(reason);
  return util::jsSlice(reason, 0, static_cast<int64_t>(REASON_LIMIT)) + "... (" +
         std::to_string(length - REASON_LIMIT) + " more chars)";
}

Outcome transform(const Input &input, const EndpointContext &context, RefFactory makeRef) {
  const std::string reason = truncateReason(input.message);
  if (input.kind == "Body" || input.kind == "ResponseHeaders") {
    EncodedFailure failure;
    failure.error = protocol::UnknownError{
        "Server failed to encode its response. Check server logs for details.", resolvedRef(makeRef)};
    schema::Json annotations = schema::Json::object();
    annotations["ref"] = *failure.error.ref;
    annotations["kind"] = input.kind;
    annotations["endpoint"] = context.group + "." + context.endpoint;
    annotations["route"] = context.method + " " + context.path;
    annotations["reason"] = reason;
    failure.log.level = "ERROR";
    failure.log.message = "failed to encode response";
    failure.log.annotations = std::move(annotations);
    return failure;
  }

  RejectedRequest rejected;
  rejected.error = protocol::InvalidRequestError{reason, input.kind, std::nullopt};
  schema::Json annotations = schema::Json::object();
  annotations["kind"] = input.kind;
  annotations["reason"] = reason;
  rejected.log.level = "WARN";
  rejected.log.message = "schema rejection";
  rejected.log.annotations = std::move(annotations);
  return rejected;
}

}  // namespace lazycode::server::middleware::schema_error
