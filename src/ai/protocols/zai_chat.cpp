#include "ai/protocols/zai_chat.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::protocols::zai_chat {
namespace {

bool asciiDigit(char value) { return value >= '0' && value <= '9'; }

char asciiLower(char value) {
  if (value >= 'A' && value <= 'Z') return static_cast<char>(value + ('a' - 'A'));
  return value;
}

bool matchGlmPrefix(const std::string &value, std::size_t at) {
  static constexpr const char prefix[] = "glm-";
  for (std::size_t index = 0; index < 4; ++index)
    if (asciiLower(value[at + index]) != prefix[index]) return false;
  return true;
}

std::size_t skipLeadingZeros(const std::string &value, std::size_t start, std::size_t end) {
  while (start + 1 < end && value[start] == '0') ++start;
  return start;
}

bool majorGreaterThan4(const std::string &value, std::size_t start, std::size_t end) {
  const std::size_t first = skipLeadingZeros(value, start, end);
  if (end - first > 1) return true;
  return value[first] > '4';
}

bool majorEquals4(const std::string &value, std::size_t start, std::size_t end) {
  const std::size_t first = skipLeadingZeros(value, start, end);
  return end - first == 1 && value[first] == '4';
}

bool minorAtLeast6(const std::string &value, std::size_t start, std::size_t end) {
  const std::size_t first = skipLeadingZeros(value, start, end);
  if (end - first > 1) return true;
  return value[first] >= '6';
}

// Tool streaming was introduced in GLM-4.6; later versions inherit support.
bool supportsToolStreaming(const std::string &modelID) {
  const std::size_t size = modelID.size();
  for (std::size_t i = 0; i < size; ++i) {
    if (i > 0 && modelID[i - 1] != '/') continue;
    if (i + 4 > size || !matchGlmPrefix(modelID, i)) continue;
    std::size_t p = i + 4;
    if (p >= size || !asciiDigit(modelID[p])) continue;
    const std::size_t majorStart = p;
    while (p < size && asciiDigit(modelID[p])) ++p;
    const std::size_t majorEnd = p;
    bool hasMinor = false;
    std::size_t minorStart = 0;
    std::size_t minorEnd = 0;
    if (p < size && modelID[p] == '.') {
      const std::size_t q = p + 1;
      if (q < size && asciiDigit(modelID[q])) {
        hasMinor = true;
        minorStart = q;
        p = q;
        while (p < size && asciiDigit(modelID[p])) ++p;
        minorEnd = p;
      }
    }
    if (!(p == size || modelID[p] == '-')) continue;
    if (majorGreaterThan4(modelID, majorStart, majorEnd)) return true;
    if (!majorEquals4(modelID, majorStart, majorEnd)) return false;
    return hasMinor && minorAtLeast6(modelID, minorStart, minorEnd);
  }
  return false;
}

template <class T>
void setOrErase(Json &body, const char *key, const std::optional<T> &value) {
  if (value)
    body[key] = *value;
  else
    body.erase(key);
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
    out.reasoningEffort = fields.optional<std::string>("reasoningEffort");
    if (fields.has("thinking")) {
      const Json value = fields.required<Json>("thinking");
      lazycode::schema::ObjectDecoder thinking(value, "thinking");
      if (!value.is_object())
        thinking.failHere("expected object, got " + std::string(value.type_name()));
      Thinking decoded;
      decoded.type = thinking.optional<std::string>("type");
      decoded.clear_thinking = thinking.optional<bool>("clear_thinking");
      out.thinking = std::move(decoded);
    }
    out.toolStream = fields.optional<bool>("toolStream");
    out.doSample = fields.optional<bool>("doSample");
    if (fields.has("responseFormat")) {
      const Json value = fields.required<Json>("responseFormat");
      lazycode::schema::ObjectDecoder format(value, "responseFormat");
      if (!value.is_object())
        format.failHere("expected object, got " + std::string(value.type_name()));
      ResponseFormat decoded;
      decoded.type = format.required<std::string>("type");
      out.responseFormat = std::move(decoded);
    }
    out.requestID = fields.optional<std::string>("requestID");
    out.userID = fields.optional<std::string>("userID");
    return Outcome::ok(std::move(out));
  } catch (const lazycode::schema::DecodeFailure &failure) {
    return Outcome::err(shared::invalidRequest(failure.error.message()));
  }
}

schema::LanguageModelCompatibility compatibility() {
  schema::LanguageModelCompatibility out;
  out.maxTokensField = lazycode::schema::model_compatibility::MaxTokensField::max_tokens;
  out.reasoningField = "reasoning_content";
  out.zaiToolStream = false;
  return out;
}

schema::Capabilities capabilities() {
  schema::Capabilities out;
  schema::Capabilities::Tools tools;
  tools.strict = false;
  out.tools = std::move(tools);
  return out;
}

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "zai-chat";
  patch.nativeKeys = nativeKeys;
  patch.from = [](const route::Request &request,
                  const std::function<route::protocol::Effect<Json>(const route::Request &)> &base)
      -> route::protocol::Effect<Json> {
    using Outcome = lazycode::Result<Json, schema::AIError>;
    const Json nativeInput =
        (!request.native || request.native->is_null()) ? Json::object() : *request.native;
    auto decoded = decodeOptions(nativeInput);
    if (!decoded) co_return Outcome::err(decoded.error());
    const Options &options = decoded.value();
    auto result = co_await base(request);
    if (!result) co_return Outcome::err(result.error());
    Json body = std::move(result).value();

    body.erase("thinking");
    if (options.thinking) {
      Json thinking = Json::object();
      if (options.thinking->type) thinking["type"] = *options.thinking->type;
      if (options.thinking->clear_thinking)
        thinking["clear_thinking"] = *options.thinking->clear_thinking;
      body["thinking"] = std::move(thinking);
    }

    body.erase("tool_stream");
    std::optional<bool> toolStream = options.toolStream;
    if (!toolStream) {
      const bool hasTools = body.contains("tools") && body["tools"].is_array() && !body["tools"].empty();
      if (hasTools && supportsToolStreaming(request.model.id)) toolStream = true;
    }
    if (toolStream) body["tool_stream"] = *toolStream;

    setOrErase(body, "do_sample", options.doSample);
    body.erase("response_format");
    if (options.responseFormat) body["response_format"] = Json{{"type", options.responseFormat->type}};
    setOrErase(body, "request_id", options.requestID);
    setOrErase(body, "user_id", options.userID);
    co_return Outcome::ok(std::move(body));
  };
  return route::protocol::extend(openai_chat::protocol(), patch);
}

api::LanguageApi api() {
  route::LanguageProtocol nextProtocol = protocol();
  api::LanguageApi out = openai_chat::api();
  auto wire = std::make_shared<api::LanguageWire>(*out.wire);
  wire->protocol = nextProtocol;
  out.wire = std::move(wire);
  out.host.nativeKeys = nextProtocol.nativeKeys;
  api::LanguageSettings settings;
  settings.capabilities = api::ByModel<schema::Capabilities>(capabilities());
  return api::withLanguage(std::move(out), settings);
}

}  // namespace lazycode::ai::protocols::zai_chat
