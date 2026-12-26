#include "server/request_tracing.hpp"

namespace lazycode::server::request_tracing {

const std::vector<std::string_view> &redactedUrlParams() {
  // UrlParams.CurrentRedactedNames.defaultValue() in Effect 4.1.0, followed
  // by this server's URL credentials in upstream order.
  static const std::vector<std::string_view> names = {
      "X-Amz-Signature",
      "X-Amz-Credential",
      "X-Amz-Security-Token",
      "AWSAccessKeyId",
      "Signature",
      "sig",
      "X-Goog-Signature",
      AUTH_TOKEN_QUERY,
      protocol::groups::MACHINE_FILE_TICKET_QUERY,
  };
  return names;
}

}  // namespace lazycode::server::request_tracing
