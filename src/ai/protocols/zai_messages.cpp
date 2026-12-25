#include "ai/protocols/zai_messages.hpp"

#include <string>
#include <utility>

#include "ai/protocols/anthropic_messages.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::protocols::zai_messages {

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
      out.thinking = std::move(decoded);
    }
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "zai-messages";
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
    // Z.AI accepts enabled thinking without Anthropic's mandatory token budget.
    body.erase("thinking");
    if (options.thinking) body["thinking"] = Json{{"type", options.thinking->type}};
    co_return Outcome::ok(std::move(body));
  };
  return route::protocol::extend(anthropic_messages::protocol(), patch);
}

api::LanguageApi api() { return anthropic_messages::compatibleApi(protocol()); }

}  // namespace lazycode::ai::protocols::zai_messages
