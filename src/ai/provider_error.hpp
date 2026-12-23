#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::provider_error {

// One provider failure as it arrived: a summary message, optionally the wire
// body and parsed data, the HTTP context and retry hints.
struct ProviderFailure {
  std::string message;
  std::optional<int> status;
  std::optional<std::string> rawBody;
  std::optional<lazycode::schema::Json> data;
  std::optional<schema::HttpContext> http;
  std::optional<schema::Defect> cause;
  std::optional<uint32_t> retryAfterMs;
  std::optional<schema::HttpRateLimitDetails> rateLimit;
};

// Whether a message reads as a context-window overflow.
bool isContextOverflowMessage(const std::string &message);

// The human-readable message a provider error body carries, when it has one.
std::optional<std::string> providerErrorMessage(const std::string &body);

// Classifies a failure into the AI error reason it represents.
schema::AIErrorReason classifyProviderFailure(const ProviderFailure &input);

// A provider configuration failure as a full AI error.
schema::AIError configurationError(const std::string &provider, const std::string &message);

}  // namespace lazycode::ai::provider_error
