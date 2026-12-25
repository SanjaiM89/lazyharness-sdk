#include "schema/console_access.hpp"

namespace lazycode::schema::console_access {

namespace {

const credential::Metadata *metadataOf(const credential::Value &value) {
  return std::visit<const credential::Metadata *>(
      [](const auto &item) -> const credential::Metadata * { return item.metadata ? &*item.metadata : nullptr; }, value);
}

const Json *metadataString(const credential::Metadata *metadata, std::string_view key) {
  if (metadata == nullptr) return nullptr;
  const auto it = metadata->find(std::string(key));
  if (it == metadata->end() || !it->second.is_string()) return nullptr;
  return &it->second;
}

std::map<std::string, std::string> headersFor(const credential::OAuth &value) {
  std::map<std::string, std::string> result;
  result["authorization"] = "Bearer " + value.access;
  const auto orgID = metadataString(value.metadata ? &*value.metadata : nullptr, "orgID");
  if (orgID != nullptr) result["x-org-id"] = orgID->get<std::string>();
  return result;
}

std::map<std::string, std::string> headersFor(const credential::Key &value) {
  std::map<std::string, std::string> result;
  result["authorization"] = "Bearer " + value.key;
  const auto orgID = metadataString(value.metadata ? &*value.metadata : nullptr, "orgID");
  if (orgID != nullptr) result["x-org-id"] = orgID->get<std::string>();
  return result;
}

}  // namespace

std::string server(const credential::Value &value) {
  std::string resolved(defaultServer);
  if (const auto configured = metadataString(metadataOf(value), "server"); configured != nullptr) {
    resolved = configured->get<std::string>();
  }
  constexpr std::string_view retired = "https://console.opencode.ai";
  if (resolved.starts_with(retired) &&
      (resolved.size() == retired.size() || resolved[retired.size()] == '/')) {
    resolved = std::string(defaultServer) + resolved.substr(retired.size());
  }
  return resolved;
}

std::map<std::string, std::string> headers(const KeyOrOAuth &value) {
  return std::visit([](const auto &item) { return headersFor(item); }, value);
}

Request buildRequest(const RequestInput &input) {
  Request request;
  request.method = input.method;
  request.url = input.url;
  request.headers = input.headers;
  if (!request.headers.contains("accept")) request.headers["accept"] = "application/json";
  request.body = input.body;
  if (input.body) {
    if (std::holds_alternative<std::vector<uint8_t>>(*input.body)) {
      request.headers["content-type"] = "application/octet-stream";
    } else {
      request.headers["content-type"] = "application/json";
    }
  }
  return request;
}

std::optional<Json> problem(std::string_view body) {
  try {
    return Json::parse(body.begin(), body.end());
  } catch (const Json::exception &) {
    return std::nullopt;
  }
}

}  // namespace lazycode::schema::console_access
