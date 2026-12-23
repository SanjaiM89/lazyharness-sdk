#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::utils::provider_codes {

// Error codes a provider error body carries, in their original case.
std::vector<std::string> providerCodes(const lazycode::schema::Json &value);

// AWS restJson1 error type: namespaced (`ns#Name`) and suffixed (`Name:uri`)
// values keep only the shape name.
std::vector<std::string> awsErrorType(const lazycode::schema::Json &value);

// The primary code a failed response or error event reports: its body's first
// code, else AWS's `x-amzn-errortype`.
std::optional<std::string> reportedCode(const std::optional<std::string> &body,
                                       const std::optional<std::map<std::string, std::string>> &headers);

}  // namespace lazycode::ai::utils::provider_codes
