#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "ai/schema/finish.hpp"
#include "ai/schema/ids.hpp"
#include "schema/codec.hpp"
#include "schema/tool.hpp"

namespace lazycode::ai::schema {

// The HTTP response a failure was observed on.
struct HttpContext {
  std::string url;
  int status = 0;
  std::map<std::string, std::string> headers;

  bool operator==(const HttpContext &) const = default;
};

struct HttpRateLimitDetails {
  std::optional<std::map<std::string, std::string>> limit;
  std::optional<std::map<std::string, std::string>> remaining;
  std::optional<std::map<std::string, std::string>> reset;

  bool operator==(const HttpRateLimitDetails &) const = default;
};

// The serialized shape of a thrown defect: Schema.Defect({includeStack:true}).
struct Defect {
  std::string name;
  std::string message;
  std::optional<std::string> stack;

  bool operator==(const Defect &) const = default;
};

// Fields every failure reason carries.
struct ReasonFields {
  std::string message;
  std::optional<std::string> body;
  std::optional<HttpContext> http;
  std::optional<Defect> cause;

  bool operator==(const ReasonFields &) const = default;
};

// Fields a failure the provider reported carries.
struct ProviderReportFields : ReasonFields {
  std::optional<std::string> code;

  bool operator==(const ProviderReportFields &) const = default;
};

enum class TransportType { http, websocket };
std::string_view toString(TransportType value);
std::optional<TransportType> transportTypeFromString(std::string_view value);

enum class TransportOperation { request, read, write };
std::string_view toString(TransportOperation value);
std::optional<TransportOperation> transportOperationFromString(std::string_view value);

enum class TimeoutScope { headers, chunk, total, poll };
std::string_view toString(TimeoutScope value);
std::optional<TimeoutScope> timeoutScopeFromString(std::string_view value);

enum class NetworkPhase { prepare, queue, connect, send, receive, decode, complete, fallback, close };
std::string_view toString(NetworkPhase value);
std::optional<NetworkPhase> networkPhaseFromString(std::string_view value);

enum class Delivery { not_sent, rejected, ambiguous, accepted };
std::string_view toString(Delivery value);
std::optional<Delivery> deliveryFromString(std::string_view value);

enum class Recovery { retry_connect, retry_full, rotate_and_retry_full, fallback_http, fail };
std::string_view toString(Recovery value);
std::optional<Recovery> recoveryFromString(std::string_view value);

enum class ProviderProblem { internal, incomplete_stream, unknown };
std::string_view toString(ProviderProblem value);
std::optional<ProviderProblem> providerProblemFromString(std::string_view value);

enum class JobState { running, cancelled, expired };
std::string_view toString(JobState value);
std::optional<JobState> jobStateFromString(std::string_view value);

// Throttled; send again later, after `retryAfterMs` when the provider said.
struct RateLimit : ProviderReportFields {
  std::optional<uint32_t> retryAfterMs;
  std::optional<HttpRateLimitDetails> rateLimit;

  bool isRetryable() const;

  bool operator==(const RateLimit &) const = default;
};

// Out of credits or plan limits; waiting rarely helps.
struct QuotaExceeded : ProviderReportFields {
  std::optional<uint32_t> retryAfterMs;

  bool isRetryable() const;

  bool operator==(const QuotaExceeded &) const = default;
};

// The request is longer than the model's context window.
struct ContextOverflow : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const ContextOverflow &) const = default;
};

// The request body is over the provider's size limit.
struct PayloadTooLarge : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const PayloadTooLarge &) const = default;
};

// More images, PDFs, audio or video attachments than the provider allows.
struct MediaLimit : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const MediaLimit &) const = default;
};

// The provider rejected reasoning state sent back to it.
struct InvalidReasoning : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const InvalidReasoning &) const = default;
};

// The request was rejected as sent.
struct InvalidRequest : ProviderReportFields {
  std::optional<std::string> parameter;

  bool isRetryable() const;

  bool operator==(const InvalidRequest &) const = default;
};

// Missing, invalid or unauthorized credentials.
struct Authentication : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const Authentication &) const = default;
};

// Blocked by the provider's content policy.
struct ContentFilter : ProviderReportFields {
  bool isRetryable() const;

  bool operator==(const ContentFilter &) const = default;
};

// The provider failed, and sending again may work.
struct Provider : ProviderReportFields {
  ProviderProblem problem = ProviderProblem::unknown;
  std::optional<uint32_t> retryAfterMs;

  bool isRetryable() const;

  bool operator==(const Provider &) const = default;
};

// The provider answered with output that does not decode.
struct InvalidOutput : ProviderReportFields {
  std::optional<std::string> route;

  bool isRetryable() const;

  bool operator==(const InvalidOutput &) const = default;
};

// A deadline elapsed.
struct Timeout : ReasonFields {
  std::optional<TimeoutScope> scope;
  std::optional<uint32_t> timeoutMs;
  std::optional<TransportOperation> operation;
  std::optional<std::string> url;

  bool isRetryable() const;

  bool operator==(const Timeout &) const = default;
};

// The connection failed.
struct Network : ReasonFields {
  std::optional<std::string> code;
  TransportType transport = TransportType::http;
  TransportOperation operation = TransportOperation::request;
  std::optional<std::string> url;
  std::optional<NetworkPhase> phase;
  std::optional<Delivery> delivery;
  std::optional<Recovery> recovery;

  bool isRetryable() const;

  bool operator==(const Network &) const = default;
};

// A caller-requested operation the selected route does not implement.
struct Unsupported : ReasonFields {
  std::string operation;
  std::optional<ProviderID> provider;
  std::optional<RouteID> route;

  bool isRetryable() const;

  bool operator==(const Unsupported &) const = default;
};

// Provider settings that are missing, conflicting or unsupported.
struct ProviderConfiguration : ReasonFields {
  ProviderID provider;

  bool isRetryable() const;

  bool operator==(const ProviderConfiguration &) const = default;
};

// A call that returns only a value got no complete answer.
struct Incomplete : ReasonFields {
  FinishDetails finish;

  bool isRetryable() const;

  bool operator==(const Incomplete &) const = default;
};

// A queued job that is still running, was cancelled or expired.
struct JobIncomplete : ReasonFields {
  JobState state = JobState::running;
  std::string jobId;

  bool isRetryable() const;

  bool operator==(const JobIncomplete &) const = default;
};

using AIErrorReason =
    std::variant<RateLimit, QuotaExceeded, ContextOverflow, PayloadTooLarge, MediaLimit, InvalidReasoning,
                 InvalidRequest, Authentication, ContentFilter, Provider, InvalidOutput, Timeout, Network,
                 Unsupported, ProviderConfiguration, Incomplete, JobIncomplete>;

// The `_tag` name of the reason on the wire.
std::string_view tag(const AIErrorReason &reason);

const ReasonFields &fields(const AIErrorReason &reason);
std::string message(const AIErrorReason &reason);
std::optional<HttpContext> http(const AIErrorReason &reason);
std::optional<std::string> code(const AIErrorReason &reason);
std::optional<uint32_t> retryAfterMs(const AIErrorReason &reason);
bool isRetryable(const AIErrorReason &reason);

// Every failure: `reason` says what went wrong as plain data.
// Failure type for tool execute handlers; non-ToolFailure errors are defects.
using ToolFailure = lazycode::schema::tool::Error;

struct AIError {
  static constexpr std::string_view type = "AI.Error";

  AIErrorReason reason;
  std::optional<PartialResponse> partial;

  std::string message() const;
  std::optional<int> status() const;
  std::optional<std::string> code() const;
  std::optional<uint32_t> retryAfterMs() const;
  bool isRetryable() const;
};

// Whether `reason` is a request longer than the model's context window.
bool isContextOverflow(const AIErrorReason &reason);

// A copy of `reason` with its body or HTTP context replaced. A failure the
// provider reported reads its code from them when it has none.
AIErrorReason withContext(const AIErrorReason &reason, std::optional<std::string> body,
                          std::optional<HttpContext> http);

// `error` with `partial` attached, or unchanged when there is no partial output.
AIError withPartial(AIError error, std::optional<PartialResponse> partial);

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::HttpContext> {
  static lazycode::ai::schema::HttpContext decode(const Json &value);
  static Json encode(const lazycode::ai::schema::HttpContext &value);
};

template <>
struct Codec<lazycode::ai::schema::Defect> {
  static lazycode::ai::schema::Defect decode(const Json &value);
  static Json encode(const lazycode::ai::schema::Defect &value);
};

template <>
struct Codec<lazycode::ai::schema::HttpRateLimitDetails> {
  static lazycode::ai::schema::HttpRateLimitDetails decode(const Json &value);
  static Json encode(const lazycode::ai::schema::HttpRateLimitDetails &value);
};

template <>
struct Codec<lazycode::ai::schema::AIErrorReason> {
  static lazycode::ai::schema::AIErrorReason decode(const Json &value);
  static Json encode(const lazycode::ai::schema::AIErrorReason &value);
};

template <>
struct Codec<lazycode::ai::schema::AIError> {
  static lazycode::ai::schema::AIError decode(const Json &value);
  static Json encode(const lazycode::ai::schema::AIError &value);
};

}  // namespace lazycode::schema
