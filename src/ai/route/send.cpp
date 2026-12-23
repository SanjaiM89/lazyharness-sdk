#include "ai/route/send.hpp"

#include "ai/protocols/shared.hpp"
#include "ai/schema/options.hpp"

namespace lazycode::ai::route::send {

lazycode::Result<BodyOverlay, schema::AIError> bodyWithOverlay(
    const Json &body, const std::optional<Json> &overlay,
    const std::function<std::string(const Json &)> &encodeBody) {
  if (!overlay.has_value()) return BodyOverlay{body, encodeBody(body)};
  if (!body.is_object()) {
    return protocols::shared::invalidRequest("http.body can only overlay JSON object request bodies");
  }
  const Json overlaid =
      schema::mergeJsonRecords({std::optional<Json>(body), std::optional<Json>(overlay)}).value_or(Json::object());
  return BodyOverlay{overlaid, encodeBody(overlaid)};
}

executor::HttpRequest jsonPost(const JsonRequestParts &parts) {
  Headers headers = parts.headers;
  headers.set("content-type", "application/json");
  executor::HttpRequest request;
  request.method = "POST";
  request.url = parts.url;
  request.headers = headers.toMap();
  request.body = parts.bodyText;
  return request;
}

}  // namespace lazycode::ai::route::send
