#include "ai/model_retry.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <type_traits>
#include <variant>

namespace lazycode::ai::model_retry {
namespace {

const std::set<std::string> &unreachableCodes() {
  static const std::set<std::string> codes = {"ENOTFOUND", "EAI_AGAIN", "ENETUNREACH", "EHOSTUNREACH", "ENETDOWN"};
  return codes;
}

const std::set<std::string> &notSentCodes() {
  static const std::set<std::string> codes = {"ECONNREFUSED", "ENOTFOUND", "EAI_AGAIN"};
  return codes;
}

const std::regex &certificatePattern() {
  static const std::regex value(
      R"((?:ERR_CERT_|ERR_TLS_CERT_|DEPTH_ZERO_SELF_SIGNED_CERT|SELF_SIGNED_CERT_IN_CHAIN|UNABLE_TO_VERIFY_LEAF_SIGNATURE|UNABLE_TO_GET_ISSUER_CERT|CERT_HAS_EXPIRED|CERT_NOT_YET_VALID|CERT_SIGNATURE_FAILURE|CERT_REVOKED|HOSTNAME_MISMATCH|UNKNOWN_CA|certificate verify failed|self[ -]signed certificate))",
      std::regex::ECMAScript | std::regex::icase);
  return value;
}

double jitterFactor() {
  static thread_local std::mt19937 generator(0x5eed1234u);
  static thread_local std::uniform_real_distribution<double> distribution(0.8, 1.2);
  return distribution(generator);
}

int64_t jittered(double milliseconds) { return static_cast<int64_t>(std::ceil(milliseconds * jitterFactor())); }

std::optional<uint32_t> providerRetryAfter(const Reason &reason) {
  return std::visit(
      [](const auto &item) -> std::optional<uint32_t> {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, ::lazycode::ai::schema::RateLimit> ||
                      std::is_same_v<T, ::lazycode::ai::schema::Provider>) {
          return item.retryAfterMs;
        } else {
          return std::nullopt;
        }
      },
      reason);
}

}  // namespace

Policy::Now Policy::defaultNow() {
  return []() -> int64_t {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
  };
}

Policy::Policy(Now now) : now_(std::move(now)) {}

bool isUnreachable(const Reason &reason) {
  const auto *network = std::get_if<::lazycode::ai::schema::Network>(&reason);
  return network != nullptr && network->code.has_value() && unreachableCodes().count(*network->code) != 0;
}

bool isUnreachable(const Error &error) { return isUnreachable(error.reason); }

bool isCertificateFailure(const Reason &reason) {
  const auto *network = std::get_if<::lazycode::ai::schema::Network>(&reason);
  if (network == nullptr) return false;
  const std::string text = (network->code ? *network->code : std::string()) + " " + network->message;
  return std::regex_search(text, certificatePattern());
}

std::optional<int64_t> Policy::generalDelay(const Error &cause) {
  if (generalIndex_ >= 10) return std::nullopt;
  const double base = std::min(2000.0 * std::pow(2.0, generalIndex_), 10000.0);
  generalIndex_++;
  int64_t delay = jittered(base);
  if (const auto after = providerRetryAfter(cause.reason)) {
    const int64_t minimum = std::min<int64_t>(*after, RETRY_AFTER_MAX);
    delay = std::max(delay, minimum);
  }
  return delay;
}

std::optional<int64_t> Policy::unreachableDelay() {
  const int64_t now = now_();
  if (!unreachableStarted_) {
    unreachableStarted_ = true;
    unreachableStart_ = now;
  }
  if (now - unreachableStart_ >= UNREACHABLE_WINDOW) return std::nullopt;
  const double base = std::min(2000.0 * std::pow(2.0, unreachableIndex_), static_cast<double>(UNREACHABLE_GAP_MAX));
  unreachableIndex_++;
  return std::min<int64_t>(jittered(base), UNREACHABLE_GAP_MAX);
}

std::optional<Decision> Policy::decide(const Error &cause, bool retry) {
  if (isCertificateFailure(cause.reason)) return std::nullopt;
  std::optional<int64_t> delay;
  if (retry && isUnreachable(cause)) {
    delay = unreachableDelay();
  } else {
    delay = generalDelay(cause);
  }
  if (!delay) return std::nullopt;
  attempt_++;
  if (std::holds_alternative<::lazycode::ai::schema::Timeout>(cause.reason)) timeouts_++;
  Decision decision;
  decision.attempt = attempt_;
  decision.delay = *delay;
  decision.retry = retry && timeouts_ <= 3;
  return decision;
}

bool notRun(const Error &error) {
  const auto &reason = error.reason;
  if (std::holds_alternative<::lazycode::ai::schema::ContentFilter>(reason)) return false;
  const auto http = ::lazycode::ai::schema::http(reason);
  if (http && http->status >= 400) {
    const auto hint = http->headers.find("x-should-retry");
    if (hint != http->headers.end() && (hint->second == "true" || hint->second == "false"))
      return hint->second == "true";
  }
  if (std::holds_alternative<::lazycode::ai::schema::RateLimit>(reason)) return true;
  if (const auto *provider = std::get_if<::lazycode::ai::schema::Provider>(&reason))
    return provider->http && (provider->http->status == 503 || provider->http->status == 529);
  if (const auto *network = std::get_if<::lazycode::ai::schema::Network>(&reason)) {
    return (network->delivery.has_value() &&
            *network->delivery == ::lazycode::ai::schema::Delivery::not_sent) ||
           (network->code.has_value() && notSentCodes().count(*network->code) != 0);
  }
  return false;
}

}  // namespace lazycode::ai::model_retry
