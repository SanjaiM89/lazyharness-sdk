#include "ai/protocols/alibaba_messages.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

#include "ai/protocols/anthropic_messages.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::protocols::alibaba_messages {
namespace {

Json wireNumber(double value) {
  if (std::isfinite(value) && std::floor(value) == value &&
      value >= static_cast<double>(std::numeric_limits<int64_t>::min()) &&
      value <= static_cast<double>(std::numeric_limits<int64_t>::max()))
    return Json(static_cast<int64_t>(value));
  return Json(value);
}

}  // namespace

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input) {
  using Outcome = lazycode::Result<Options, schema::AIError>;
  try {
    if (!input.is_object())
      throw lazycode::schema::DecodeFailure{
          lazycode::schema::DecodeError{{lazycode::schema::Issue{"", "expected object, got " + std::string(input.type_name())}}}};
    lazycode::schema::ObjectDecoder fields(input);
    Options out;
    out.effort = fields.optional<std::string>("effort");
    if (fields.has("thinking")) {
      const Json value = fields.required<Json>("thinking");
      lazycode::schema::ObjectDecoder thinking(value, "thinking");
      if (!value.is_object())
        thinking.failHere("expected object, got " + std::string(value.type_name()));
      Thinking decoded;
      decoded.type = thinking.required<std::string>("type");
      if (thinking.has("budgetTokens"))
        decoded.budgetTokens = thinking.required<int64_t>("budgetTokens");
      if (thinking.has("budget_tokens"))
        decoded.budget_tokens = thinking.required<int64_t>("budget_tokens");
      out.thinking = std::move(decoded);
    }
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "alibaba-messages";
  patch.nativeKeys = {"effort", "thinking"};
  patch.from = [](const route::Request &request,
                  const std::function<route::protocol::Effect<Json>(const route::Request &)> &base)
      -> route::protocol::Effect<Json> {
    using Outcome = lazycode::Result<Json, schema::AIError>;
    const Json nativeInput =
        (!request.native || request.native->is_null()) ? Json::object() : *request.native;
    auto decoded = decodeOptions(nativeInput);
    if (!decoded) co_return Outcome::err(decoded.error());
    const Options &options = decoded.value();
    route::Request modified = request;
    Json native = (request.native && request.native->is_object()) ? *request.native : Json::object();
    native.erase("thinking");
    modified.native = std::move(native);
    auto result = co_await base(modified);
    if (!result) co_return Outcome::err(result.error());
    Json body = std::move(result).value();
    // Model Studio accepts enabled thinking without Anthropic's mandatory token budget.
    body.erase("thinking");
    if (options.thinking) {
      Json thinking{{"type", options.thinking->type}};
      const std::optional<int64_t> budget =
          options.thinking->budgetTokens ? options.thinking->budgetTokens : options.thinking->budget_tokens;
      if (budget) {
        std::optional<double> maxTokens;
        if (body.contains("max_tokens") && body["max_tokens"].is_number())
          maxTokens = body["max_tokens"].get<double>();
        thinking["budget_tokens"] = wireNumber(
            shared::fitThinkingBudget(static_cast<double>(*budget), maxTokens));
      }
      body["thinking"] = std::move(thinking);
    }
    co_return Outcome::ok(std::move(body));
  };
  return route::protocol::extend(anthropic_messages::protocol(), patch);
}

api::LanguageApi api() { return anthropic_messages::compatibleApi(protocol()); }

}  // namespace lazycode::ai::protocols::alibaba_messages
