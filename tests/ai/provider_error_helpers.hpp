#pragma once

// Shared helpers for the provider-error tests. The upstream tests build
// failures from object literals and read properties; these mirror that.

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/provider_error.hpp"

namespace provider_error_test {

namespace ais = lazycode::ai::schema;
namespace pe = lazycode::ai::provider_error;
using Json = lazycode::schema::Json;

inline std::string tagOf(const ais::AIErrorReason &reason) { return std::string(ais::tag(reason)); }

inline std::string messageOf(const ais::AIErrorReason &reason) { return ais::message(reason); }

inline std::optional<std::string> codeOf(const ais::AIErrorReason &reason) { return ais::code(reason); }

inline std::optional<std::string> bodyOf(const ais::AIErrorReason &reason) { return ais::fields(reason).body; }

inline ais::AIError errorOf(ais::AIErrorReason reason) { return ais::AIError{std::move(reason), std::nullopt}; }

inline ais::HttpContext http(std::string url, int status, std::map<std::string, std::string> headers = {}) {
  return ais::HttpContext{std::move(url), status, std::move(headers)};
}

inline pe::ProviderFailure failure(std::string message, std::optional<int> status = std::nullopt,
                                   std::optional<std::string> rawBody = std::nullopt) {
  pe::ProviderFailure input;
  input.message = std::move(message);
  input.status = status;
  input.rawBody = std::move(rawBody);
  return input;
}

inline std::string classifyTag(const pe::ProviderFailure &input) {
  return tagOf(pe::classifyProviderFailure(input));
}

inline Json json(const char *text) { return Json::parse(text); }

// Reasons inherit their message (and other common fields), which C++
// designated initializers cannot name, so build them explicitly.
template <class Reason>
Reason reasonWith(std::string message) {
  Reason value;
  value.message = std::move(message);
  return value;
}

inline ais::Provider providerReason(std::string message, ais::ProviderProblem problem) {
  ais::Provider value;
  value.message = std::move(message);
  value.problem = problem;
  return value;
}

}  // namespace provider_error_test
