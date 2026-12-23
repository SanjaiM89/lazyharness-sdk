#include "ai/utils/provider_codes.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "ai/utils/json.hpp"
#include "ai/utils/record.hpp"

namespace lazycode::ai::utils::provider_codes {

namespace {

using lazycode::schema::Json;

void pushString(std::vector<std::string> &out, const Json *value) {
  if (value && value->is_string()) out.push_back(value->get<std::string>());
}

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

}  // namespace

std::vector<std::string> awsErrorType(const Json &value) {
  if (!value.is_string()) return {};
  std::string text = value.get<std::string>();
  // Drop a `:uri` suffix, then a `namespace#` prefix.
  text = text.substr(0, text.find(':'));
  text = text.substr(text.find('#') == std::string::npos ? 0 : text.find('#') + 1);
  return text.empty() ? std::vector<std::string>{} : std::vector<std::string>{text};
}

std::vector<std::string> providerCodes(const Json &value) {
  std::optional<Json> decoded;
  if (value.is_string()) {
    try {
      decoded = json::decodeJson(value.get<std::string>());
    } catch (...) {
      return {};
    }
  } else {
    decoded = value;
  }

  std::optional<Json> root;
  if (record::isRecord(*decoded)) {
    root = *decoded;
  } else if (decoded->is_array() && decoded->size() == 1) {
    const Json &item = (*decoded)[0];
    const Json *error = member(item, "error");
    if (record::isRecord(item) && error != nullptr && record::isRecord(*error)) root = item;
  }
  if (!root) return {};

  const Json *error = member(*root, "error");
  if (error && !record::isRecord(*error)) error = nullptr;
  const Json *inner = error ? member(*error, "innererror") : nullptr;
  if (inner && !record::isRecord(*inner)) inner = nullptr;
  const Json *metadata = error ? member(*error, "metadata") : nullptr;
  if (metadata && !record::isRecord(*metadata)) metadata = nullptr;
  const Json *response = member(*root, "response");
  if (response && !record::isRecord(*response)) response = nullptr;
  const Json *responseError = response ? member(*response, "error") : nullptr;
  if (responseError && !record::isRecord(*responseError)) responseError = nullptr;
  const Json *exception = member(*root, "exception");
  if (exception && !record::isRecord(*exception)) exception = nullptr;

  std::vector<std::string> codes;
  pushString(codes, member(*root, "code"));
  for (const auto &code : awsErrorType(member(*root, "__type") ? *member(*root, "__type") : Json())) {
    codes.push_back(code);
  }
  for (const auto &code : awsErrorType(member(*root, "code") ? *member(*root, "code") : Json())) {
    codes.push_back(code);
  }
  pushString(codes, member(*root, "error_type"));
  if (error) {
    pushString(codes, member(*error, "code"));
    pushString(codes, member(*error, "type"));
    pushString(codes, member(*error, "status"));
    pushString(codes, member(*error, "error_type"));
    // Google `google.rpc.ErrorInfo` details carry the specific reason.
    if (const Json *details = member(*error, "details"); details && details->is_array()) {
      for (const Json &detail : *details) {
        if (record::isRecord(detail)) pushString(codes, member(detail, "reason"));
      }
    }
  }
  if (inner) pushString(codes, member(*inner, "code"));
  if (metadata) pushString(codes, member(*metadata, "error_type"));
  if (responseError) pushString(codes, member(*responseError, "code"));
  if (response) pushString(codes, member(*response, "error_type"));
  if (exception) pushString(codes, member(*exception, "type"));
  return codes;
}

std::optional<std::string> reportedCode(const std::optional<std::string> &body,
                                       const std::optional<std::map<std::string, std::string>> &headers) {
  std::vector<std::string> codes;
  if (body) codes = providerCodes(Json(*body));
  if (headers) {
    const auto found = headers->find("x-amzn-errortype");
    if (found != headers->end()) {
      for (const auto &code : awsErrorType(Json(found->second))) codes.push_back(code);
    }
  }
  if (codes.empty()) return std::nullopt;
  return codes.front();
}

}  // namespace lazycode::ai::utils::provider_codes
