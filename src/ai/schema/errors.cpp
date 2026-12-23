#include "ai/schema/errors.hpp"

#include <type_traits>
#include <utility>

#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::schema {

using lazycode::schema::Json;
using lazycode::schema::ObjectDecoder;
using lazycode::schema::put;

namespace {

const char *name(TransportType value) {
  switch (value) {
    case TransportType::http: return "http";
    case TransportType::websocket: return "websocket";
  }
  return "http";
}
const char *name(TransportOperation value) {
  switch (value) {
    case TransportOperation::request: return "request";
    case TransportOperation::read: return "read";
    case TransportOperation::write: return "write";
  }
  return "request";
}
const char *name(TimeoutScope value) {
  switch (value) {
    case TimeoutScope::headers: return "headers";
    case TimeoutScope::chunk: return "chunk";
    case TimeoutScope::total: return "total";
    case TimeoutScope::poll: return "poll";
  }
  return "headers";
}
const char *name(NetworkPhase value) {
  switch (value) {
    case NetworkPhase::prepare: return "prepare";
    case NetworkPhase::queue: return "queue";
    case NetworkPhase::connect: return "connect";
    case NetworkPhase::send: return "send";
    case NetworkPhase::receive: return "receive";
    case NetworkPhase::decode: return "decode";
    case NetworkPhase::complete: return "complete";
    case NetworkPhase::fallback: return "fallback";
    case NetworkPhase::close: return "close";
  }
  return "prepare";
}
const char *name(Delivery value) {
  switch (value) {
    case Delivery::not_sent: return "not-sent";
    case Delivery::rejected: return "rejected";
    case Delivery::ambiguous: return "ambiguous";
    case Delivery::accepted: return "accepted";
  }
  return "not-sent";
}
const char *name(Recovery value) {
  switch (value) {
    case Recovery::retry_connect: return "retry-connect";
    case Recovery::retry_full: return "retry-full";
    case Recovery::rotate_and_retry_full: return "rotate-and-retry-full";
    case Recovery::fallback_http: return "fallback-http";
    case Recovery::fail: return "fail";
  }
  return "fail";
}
const char *name(ProviderProblem value) {
  switch (value) {
    case ProviderProblem::internal: return "internal";
    case ProviderProblem::incomplete_stream: return "incomplete-stream";
    case ProviderProblem::unknown: return "unknown";
  }
  return "unknown";
}
const char *name(JobState value) {
  switch (value) {
    case JobState::running: return "running";
    case JobState::cancelled: return "cancelled";
    case JobState::expired: return "expired";
  }
  return "running";
}

std::optional<bool> retryHint(const std::optional<HttpContext> &http) {
  if (!http || http->status < 400) return std::nullopt;
  const auto header = http->headers.find("x-should-retry");
  if (header == http->headers.end()) return std::nullopt;
  if (header->second == "true") return true;
  if (header->second == "false") return false;
  return std::nullopt;
}

template <class T>
std::string_view reasonTag() {
  if constexpr (std::is_same_v<T, RateLimit>) return "RateLimit";
  else if constexpr (std::is_same_v<T, QuotaExceeded>) return "QuotaExceeded";
  else if constexpr (std::is_same_v<T, ContextOverflow>) return "ContextOverflow";
  else if constexpr (std::is_same_v<T, PayloadTooLarge>) return "PayloadTooLarge";
  else if constexpr (std::is_same_v<T, MediaLimit>) return "MediaLimit";
  else if constexpr (std::is_same_v<T, InvalidReasoning>) return "InvalidReasoning";
  else if constexpr (std::is_same_v<T, InvalidRequest>) return "InvalidRequest";
  else if constexpr (std::is_same_v<T, Authentication>) return "Authentication";
  else if constexpr (std::is_same_v<T, ContentFilter>) return "ContentFilter";
  else if constexpr (std::is_same_v<T, Provider>) return "Provider";
  else if constexpr (std::is_same_v<T, InvalidOutput>) return "InvalidOutput";
  else if constexpr (std::is_same_v<T, Timeout>) return "Timeout";
  else if constexpr (std::is_same_v<T, Network>) return "Network";
  else if constexpr (std::is_same_v<T, Unsupported>) return "Unsupported";
  else if constexpr (std::is_same_v<T, ProviderConfiguration>) return "ProviderConfiguration";
  else if constexpr (std::is_same_v<T, Incomplete>) return "Incomplete";
  else return "JobIncomplete";
}

const std::optional<HttpContext> &httpOf(const ReasonFields &fields) { return fields.http; }

Json encodeReasonFields(const ReasonFields &value) {
  Json out = Json::object();
  put(out, "message", value.message);
  put(out, "body", value.body);
  put(out, "http", value.http);
  put(out, "cause", value.cause);
  return out;
}

ReasonFields readReasonFields(ObjectDecoder &fields) {
  ReasonFields out;
  out.message = fields.required<std::string>("message");
  out.body = fields.optional<std::string>("body");
  out.http = fields.optional<HttpContext>("http");
  out.cause = fields.optional<Defect>("cause");
  return out;
}

ProviderReportFields readProviderReportFields(ObjectDecoder &fields) {
  ProviderReportFields out;
  static_cast<ReasonFields &>(out) = readReasonFields(fields);
  out.code = fields.optional<std::string>("code");
  return out;
}

}  // namespace

std::string_view toString(TransportType value) { return name(value); }
std::optional<TransportType> transportTypeFromString(std::string_view value) {
  if (value == "http") return TransportType::http;
  if (value == "websocket") return TransportType::websocket;
  return std::nullopt;
}
std::string_view toString(TransportOperation value) { return name(value); }
std::optional<TransportOperation> transportOperationFromString(std::string_view value) {
  if (value == "request") return TransportOperation::request;
  if (value == "read") return TransportOperation::read;
  if (value == "write") return TransportOperation::write;
  return std::nullopt;
}
std::string_view toString(TimeoutScope value) { return name(value); }
std::optional<TimeoutScope> timeoutScopeFromString(std::string_view value) {
  if (value == "headers") return TimeoutScope::headers;
  if (value == "chunk") return TimeoutScope::chunk;
  if (value == "total") return TimeoutScope::total;
  if (value == "poll") return TimeoutScope::poll;
  return std::nullopt;
}
std::string_view toString(NetworkPhase value) { return name(value); }
std::optional<NetworkPhase> networkPhaseFromString(std::string_view value) {
  if (value == "prepare") return NetworkPhase::prepare;
  if (value == "queue") return NetworkPhase::queue;
  if (value == "connect") return NetworkPhase::connect;
  if (value == "send") return NetworkPhase::send;
  if (value == "receive") return NetworkPhase::receive;
  if (value == "decode") return NetworkPhase::decode;
  if (value == "complete") return NetworkPhase::complete;
  if (value == "fallback") return NetworkPhase::fallback;
  if (value == "close") return NetworkPhase::close;
  return std::nullopt;
}
std::string_view toString(Delivery value) { return name(value); }
std::optional<Delivery> deliveryFromString(std::string_view value) {
  if (value == "not-sent") return Delivery::not_sent;
  if (value == "rejected") return Delivery::rejected;
  if (value == "ambiguous") return Delivery::ambiguous;
  if (value == "accepted") return Delivery::accepted;
  return std::nullopt;
}
std::string_view toString(Recovery value) { return name(value); }
std::optional<Recovery> recoveryFromString(std::string_view value) {
  if (value == "retry-connect") return Recovery::retry_connect;
  if (value == "retry-full") return Recovery::retry_full;
  if (value == "rotate-and-retry-full") return Recovery::rotate_and_retry_full;
  if (value == "fallback-http") return Recovery::fallback_http;
  if (value == "fail") return Recovery::fail;
  return std::nullopt;
}
std::string_view toString(ProviderProblem value) { return name(value); }
std::optional<ProviderProblem> providerProblemFromString(std::string_view value) {
  if (value == "internal") return ProviderProblem::internal;
  if (value == "incomplete-stream") return ProviderProblem::incomplete_stream;
  if (value == "unknown") return ProviderProblem::unknown;
  return std::nullopt;
}
std::string_view toString(JobState value) { return name(value); }
std::optional<JobState> jobStateFromString(std::string_view value) {
  if (value == "running") return JobState::running;
  if (value == "cancelled") return JobState::cancelled;
  if (value == "expired") return JobState::expired;
  return std::nullopt;
}

bool RateLimit::isRetryable() const { return retryHint(http).value_or(true); }
bool QuotaExceeded::isRetryable() const {
  if (body && body->find("FreeLimitGoActiveError") != std::string::npos) return false;
  return retryHint(http).value_or(false);
}
bool ContextOverflow::isRetryable() const { return retryHint(http).value_or(false); }
bool PayloadTooLarge::isRetryable() const { return retryHint(http).value_or(false); }
bool MediaLimit::isRetryable() const { return retryHint(http).value_or(false); }
bool InvalidReasoning::isRetryable() const { return retryHint(http).value_or(false); }
bool InvalidRequest::isRetryable() const { return retryHint(http).value_or(false); }
bool Authentication::isRetryable() const { return retryHint(http).value_or(false); }
bool ContentFilter::isRetryable() const { return retryHint(http).value_or(false); }
bool Provider::isRetryable() const { return retryHint(http).value_or(true); }
bool InvalidOutput::isRetryable() const { return retryHint(http).value_or(false); }
bool Timeout::isRetryable() const { return retryHint(http).value_or(scope != TimeoutScope::poll); }
bool Network::isRetryable() const {
  return retryHint(http).value_or(delivery != Delivery::rejected &&
                                  (delivery != Delivery::accepted || operation == TransportOperation::read));
}
bool Unsupported::isRetryable() const { return retryHint(http).value_or(false); }
bool ProviderConfiguration::isRetryable() const { return false; }
bool Incomplete::isRetryable() const { return retryHint(http).value_or(false); }
bool JobIncomplete::isRetryable() const { return retryHint(http).value_or(false); }

std::string_view tag(const AIErrorReason &reason) {
  return std::visit([](const auto &item) { return reasonTag<std::decay_t<decltype(item)>>(); }, reason);
}

const ReasonFields &fields(const AIErrorReason &reason) {
  return std::visit([](const auto &item) -> const ReasonFields & { return item; }, reason);
}

std::string message(const AIErrorReason &reason) { return fields(reason).message; }

std::optional<HttpContext> http(const AIErrorReason &reason) { return httpOf(fields(reason)); }

std::optional<std::string> code(const AIErrorReason &reason) {
  return std::visit(
      [](const auto &item) -> std::optional<std::string> {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, Network> || std::is_base_of_v<ProviderReportFields, T>) {
          return item.code;
        } else {
          return std::nullopt;
        }
      },
      reason);
}

std::optional<uint32_t> retryAfterMs(const AIErrorReason &reason) {
  return std::visit(
      [](const auto &item) -> std::optional<uint32_t> {
        if constexpr (requires { item.retryAfterMs; }) {
          return item.retryAfterMs;
        } else {
          return std::nullopt;
        }
      },
      reason);
}

bool isRetryable(const AIErrorReason &reason) {
  return std::visit([](const auto &item) { return item.isRetryable(); }, reason);
}

std::string AIError::message() const { return lazycode::ai::schema::message(reason); }
std::optional<int> AIError::status() const {
  const auto value = http(reason);
  return value ? std::optional<int>(value->status) : std::nullopt;
}
std::optional<std::string> AIError::code() const { return lazycode::ai::schema::code(reason); }
std::optional<uint32_t> AIError::retryAfterMs() const { return lazycode::ai::schema::retryAfterMs(reason); }
bool AIError::isRetryable() const { return lazycode::ai::schema::isRetryable(reason); }

bool isContextOverflow(const AIErrorReason &reason) {
  return std::holds_alternative<ContextOverflow>(reason);
}

AIErrorReason withContext(const AIErrorReason &reason, std::optional<std::string> body,
                          std::optional<HttpContext> http) {
  AIErrorReason next = reason;
  std::visit(
      [&](auto &item) {
        ReasonFields &base = item;
        if (body) base.body = std::move(body);
        if (http) base.http = std::move(http);
      },
      next);
  std::visit(
      [](auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (!std::is_same_v<T, Network> && std::is_base_of_v<ProviderReportFields, T>) {
          if (!item.code) {
            const std::optional<std::map<std::string, std::string>> headers =
                item.http ? std::optional<std::map<std::string, std::string>>(item.http->headers) : std::nullopt;
            item.code = utils::provider_codes::reportedCode(item.body, headers);
          }
        }
      },
      next);
  return next;
}

AIError withPartial(AIError error, std::optional<PartialResponse> partial) {
  if (!partial) return error;
  error.partial = std::move(partial);
  return error;
}

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

using lazycode::ai::schema::AIError;
using lazycode::ai::schema::AIErrorReason;
using lazycode::ai::schema::Defect;
using lazycode::ai::schema::HttpContext;
using lazycode::ai::schema::HttpRateLimitDetails;

HttpContext Codec<HttpContext>::decode(const Json &value) {
  ObjectDecoder fields(value);
  HttpContext out;
  out.url = fields.required<std::string>("url");
  out.status = fields.required<int32_t>("status");
  if (out.status < 100 || out.status > 599) fields.fail("status", "expected an HTTP status between 100 and 599");
  out.headers = fields.required<std::map<std::string, std::string>>("headers");
  return out;
}

Json Codec<HttpContext>::encode(const HttpContext &value) {
  Json out = Json::object();
  put(out, "url", value.url);
  put(out, "status", value.status);
  put(out, "headers", value.headers);
  return out;
}

Defect Codec<Defect>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Defect out;
  out.name = fields.required<std::string>("name");
  out.message = fields.required<std::string>("message");
  out.stack = fields.optional<std::string>("stack");
  return out;
}

Json Codec<Defect>::encode(const Defect &value) {
  Json out = Json::object();
  put(out, "name", value.name);
  put(out, "message", value.message);
  put(out, "stack", value.stack);
  return out;
}

HttpRateLimitDetails Codec<HttpRateLimitDetails>::decode(const Json &value) {
  ObjectDecoder fields(value);
  HttpRateLimitDetails out;
  out.limit = fields.optional<std::map<std::string, std::string>>("limit");
  out.remaining = fields.optional<std::map<std::string, std::string>>("remaining");
  out.reset = fields.optional<std::map<std::string, std::string>>("reset");
  return out;
}

Json Codec<HttpRateLimitDetails>::encode(const HttpRateLimitDetails &value) {
  Json out = Json::object();
  put(out, "limit", value.limit);
  put(out, "remaining", value.remaining);
  put(out, "reset", value.reset);
  return out;
}

namespace {

Json encodeReason(const AIErrorReason &value) {
  using lazycode::ai::schema::Delivery;
  using lazycode::ai::schema::Network;
  using lazycode::ai::schema::NetworkPhase;
  using lazycode::ai::schema::ProviderReportFields;
  using lazycode::ai::schema::ReasonFields;
  using lazycode::ai::schema::Recovery;
  using lazycode::ai::schema::TransportOperation;
  using lazycode::ai::schema::TransportType;

  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = lazycode::ai::schema::encodeReasonFields(item);
        out["_tag"] = std::string(lazycode::ai::schema::reasonTag<T>());
        if constexpr (std::is_base_of_v<ProviderReportFields, T>) put(out, "code", item.code);
        if constexpr (std::is_same_v<T, lazycode::ai::schema::RateLimit>) {
          put(out, "retryAfterMs", item.retryAfterMs);
          put(out, "rateLimit", item.rateLimit);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::QuotaExceeded>) {
          put(out, "retryAfterMs", item.retryAfterMs);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::InvalidRequest>) {
          put(out, "parameter", item.parameter);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::Provider>) {
          out["problem"] = std::string(lazycode::ai::schema::toString(item.problem));
          put(out, "retryAfterMs", item.retryAfterMs);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::InvalidOutput>) {
          put(out, "route", item.route);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::Timeout>) {
          if (item.scope) out["scope"] = std::string(lazycode::ai::schema::toString(*item.scope));
          put(out, "timeoutMs", item.timeoutMs);
          if (item.operation) out["operation"] = std::string(lazycode::ai::schema::toString(*item.operation));
          put(out, "url", item.url);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::Network>) {
          put(out, "code", item.code);
          out["transport"] = std::string(lazycode::ai::schema::toString(item.transport));
          out["operation"] = std::string(lazycode::ai::schema::toString(item.operation));
          put(out, "url", item.url);
          if (item.phase) out["phase"] = std::string(lazycode::ai::schema::toString(*item.phase));
          if (item.delivery) out["delivery"] = std::string(lazycode::ai::schema::toString(*item.delivery));
          if (item.recovery) out["recovery"] = std::string(lazycode::ai::schema::toString(*item.recovery));
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::Unsupported>) {
          out["operation"] = item.operation;
          put(out, "provider", item.provider);
          put(out, "route", item.route);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::ProviderConfiguration>) {
          out["provider"] = item.provider;
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::Incomplete>) {
          put(out, "finish", item.finish);
        } else if constexpr (std::is_same_v<T, lazycode::ai::schema::JobIncomplete>) {
          out["state"] = std::string(lazycode::ai::schema::toString(item.state));
          out["jobId"] = item.jobId;
        }
        return out;
      },
      value);
}

}  // namespace

AIErrorReason Codec<AIErrorReason>::decode(const Json &value) {
  using namespace lazycode::ai::schema;
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");

  if (tag == "RateLimit") {
    RateLimit out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    out.retryAfterMs = fields.optional<uint32_t>("retryAfterMs");
    out.rateLimit = fields.optional<HttpRateLimitDetails>("rateLimit");
    return out;
  }
  if (tag == "QuotaExceeded") {
    QuotaExceeded out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    out.retryAfterMs = fields.optional<uint32_t>("retryAfterMs");
    return out;
  }
  if (tag == "ContextOverflow") {
    ContextOverflow out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "PayloadTooLarge") {
    PayloadTooLarge out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "MediaLimit") {
    MediaLimit out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "InvalidReasoning") {
    InvalidReasoning out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "InvalidRequest") {
    InvalidRequest out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    out.parameter = fields.optional<std::string>("parameter");
    return out;
  }
  if (tag == "Authentication") {
    Authentication out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "ContentFilter") {
    ContentFilter out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    return out;
  }
  if (tag == "Provider") {
    Provider out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    const std::string problem = fields.required<std::string>("problem");
    const auto parsed = providerProblemFromString(problem);
    if (!parsed) fields.fail("problem", "unknown provider problem");
    out.problem = *parsed;
    out.retryAfterMs = fields.optional<uint32_t>("retryAfterMs");
    return out;
  }
  if (tag == "InvalidOutput") {
    InvalidOutput out;
    static_cast<ProviderReportFields &>(out) = readProviderReportFields(fields);
    out.route = fields.optional<std::string>("route");
    return out;
  }
  if (tag == "Timeout") {
    Timeout out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    const auto scope = fields.optional<std::string>("scope");
    if (scope) {
      const auto parsed = timeoutScopeFromString(*scope);
      if (!parsed) fields.fail("scope", "unknown timeout scope");
      out.scope = parsed;
    }
    out.timeoutMs = fields.optional<uint32_t>("timeoutMs");
    const auto operation = fields.optional<std::string>("operation");
    if (operation) {
      const auto parsed = transportOperationFromString(*operation);
      if (!parsed) fields.fail("operation", "unknown transport operation");
      out.operation = parsed;
    }
    out.url = fields.optional<std::string>("url");
    return out;
  }
  if (tag == "Network") {
    Network out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    out.code = fields.optional<std::string>("code");
    const std::string transport = fields.required<std::string>("transport");
    const auto parsedTransport = transportTypeFromString(transport);
    if (!parsedTransport) fields.fail("transport", "unknown transport");
    out.transport = *parsedTransport;
    const std::string operation = fields.required<std::string>("operation");
    const auto parsedOperation = transportOperationFromString(operation);
    if (!parsedOperation) fields.fail("operation", "unknown transport operation");
    out.operation = *parsedOperation;
    out.url = fields.optional<std::string>("url");
    const auto phase = fields.optional<std::string>("phase");
    if (phase) {
      const auto parsed = networkPhaseFromString(*phase);
      if (!parsed) fields.fail("phase", "unknown network phase");
      out.phase = parsed;
    }
    const auto delivery = fields.optional<std::string>("delivery");
    if (delivery) {
      const auto parsed = deliveryFromString(*delivery);
      if (!parsed) fields.fail("delivery", "unknown delivery");
      out.delivery = parsed;
    }
    const auto recovery = fields.optional<std::string>("recovery");
    if (recovery) {
      const auto parsed = recoveryFromString(*recovery);
      if (!parsed) fields.fail("recovery", "unknown recovery");
      out.recovery = parsed;
    }
    return out;
  }
  if (tag == "Unsupported") {
    Unsupported out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    out.operation = fields.required<std::string>("operation");
    out.provider = fields.optional<std::string>("provider");
    out.route = fields.optional<std::string>("route");
    return out;
  }
  if (tag == "ProviderConfiguration") {
    ProviderConfiguration out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    out.provider = fields.required<std::string>("provider");
    return out;
  }
  if (tag == "Incomplete") {
    Incomplete out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    out.finish = fields.required<lazycode::ai::schema::FinishDetails>("finish");
    return out;
  }
  if (tag == "JobIncomplete") {
    JobIncomplete out;
    static_cast<ReasonFields &>(out) = readReasonFields(fields);
    const std::string state = fields.required<std::string>("state");
    const auto parsed = jobStateFromString(state);
    if (!parsed) fields.fail("state", "unknown job state");
    out.state = *parsed;
    out.jobId = fields.required<std::string>("jobId");
    return out;
  }
  fields.fail("_tag", "unknown AI error reason");
}

Json Codec<AIErrorReason>::encode(const AIErrorReason &value) { return encodeReason(value); }

AIError Codec<AIError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != AIError::type) fields.fail("_tag", "expected AI.Error");
  AIError out;
  out.reason = fields.required<AIErrorReason>("reason");
  out.partial = fields.optional<lazycode::ai::schema::PartialResponse>("partial");
  return out;
}

Json Codec<AIError>::encode(const AIError &value) {
  Json out = Json::object();
  out["_tag"] = AIError::type;
  out["reason"] = encodeValue(value.reason);
  put(out, "partial", value.partial);
  return out;
}

}  // namespace lazycode::schema
