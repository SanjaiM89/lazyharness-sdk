#include "ai/provider_error.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/utils/json.hpp"
#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::provider_error {

namespace {

using lazycode::schema::Json;

bool matches(const std::regex &pattern, const std::string &text) { return std::regex_search(text, pattern); }

bool matchesAny(const std::string &text, const std::vector<std::regex> &patterns) {
  for (const auto &pattern : patterns) {
    if (std::regex_search(text, pattern)) return true;
  }
  return false;
}

std::regex pattern(const char *source) {
  return std::regex(source, std::regex::ECMAScript | std::regex::icase);
}

const std::vector<std::regex> &contextOverflowPatterns() {
  static const std::vector<std::regex> patterns = {
      pattern("prompt is too long"),
      pattern("input is too long for (?:the )?(?:requested|selected) model"),
      pattern("too large for the model'?s configured input limit"),
      pattern("input tokens exceeds? the model'?s? context limit"),
      pattern("exceeded this model context window limit"),
      pattern("exceeds the context window"),
      pattern("exceeds (?:the )?(?:model'?s )?maximum context length(?: of [\\d,]+ tokens?|\\s*\\([\\d,]+\\))"),
      pattern("input token count.*exceeds the maximum"),
      pattern("number of input tokens exceeds maximum length"),
      pattern("tokens in request more than max tokens allowed"),
      pattern("maximum prompt length is \\d+"),
      pattern("reduce the length of the messages"),
      pattern("requested input length \\d+ exceeds maximum input length"),
      pattern("maximum context length is \\d+ tokens"),
      pattern("exceeds (?:the )?maximum allowed input length of [\\d,]+ tokens?"),
      pattern("input(?: \\(\\d+ tokens\\))? is longer than the model'?s context length"),
      pattern("exceeds the limit of \\d+"),
      pattern("exceeds the available context size"),
      pattern("greater than the context length"),
      pattern("`inputs` tokens \\+ `max_new_tokens` must be <= \\d+"),
      pattern("context window exceeds limit"),
      pattern("context window exceeded"),
      pattern("exceeded model token limit"),
      pattern("context[_ ]length[_ ]exceeded"),
      pattern("context length is only \\d+ tokens"),
      pattern("input length.*exceeds.*context length"),
      pattern("prompt (?:too long|exceeds max length|超长)"),
      pattern("too large for model with \\d+ maximum context length"),
      pattern("prompt has [\\d,]+ tokens?, but the configured context size is [\\d,]+ tokens?"),
      pattern("model_context_window_exceeded"),
      pattern("range of input length should be"),
      pattern("too many tokens"),
      pattern("token limit exceeded"),
  };
  return patterns;
}

const std::regex &noBodyStatus() { static const std::regex value = pattern("^4(?:00|13)\\s*(status code)?\\s*\\(no body\\)"); return value; }

const std::vector<std::regex> &payloadPatterns() {
  static const std::vector<std::regex> patterns = {
      pattern("request entity too large"),
      pattern("payload too large"),
      pattern("request too large"),
      pattern("\\bdecoded body exceeds \\d+ bytes\\b"),
      pattern("\\brequest bodies must be at most \\d+(?:\\.\\d+)?\\s*(?:b|bytes|kb|kib|mb|mib|gb|gib)\\b"),
      pattern("\\bmessage size \\(\\d+ bytes\\) exceeds [\\d.]+\\s*mb limit\\b"),
      pattern("\\brequest body(?: is)? too large\\b"),
      pattern("\\brequest size exceeds the limit of\\b"),
      pattern("\\bexceeds the body size limit\\b"),
      pattern("\\brequest exceeds the maximum (?:size|number of bytes)\\b"),
      pattern("\\buse a smaller request size\\b"),
  };
  return patterns;
}

const std::vector<std::regex> &mediaLimitPatterns() {
  static const std::vector<std::regex> patterns = {
      pattern("\\btoo many (?:images?|pdfs?|videos?|audios?|media files?)\\b(?!\\s*(?:pages?|tokens?|pixels?|px|bytes?))"),
      pattern("\\btoo much media\\b"),
      pattern("\\b(?:image|pdf|video|audio) count exceeds (?:the )?(?:max(?:imum)?|limit)\\b"),
      pattern("\\brequest contains \\d+ (?:images?|pdfs?|videos?|audios?),?\\s*exceeding (?:the )?(?:max(?:imum)?|limit)\\b"),
      pattern("\\b(?:total )?number of (?:the )?(?:input )?(?:images?|pdfs?|videos?|audios?)\\b(?!\\s*(?:pages?|tokens?|pixels?|px|bytes?)).{0,20}\\bexceeds?\\b.{0,25}\\b(?:max(?:imum)?|limit)\\b"),
      pattern("\\bexceed(?:s|ed|ing) (?:the )?max(?:imum)? (?:allowed )?(?:number|count) of (?:images?|pdfs?|videos?|audios?)\\b(?!\\s*(?:pages?|tokens?|pixels?|px|bytes?))"),
      pattern("\\bat most \\d+ (?:new )?(?:image|pdf|video|audio)(?:s|\\(s\\))?\\b(?!\\s*(?:pixels?|px|mb|mib|kb|kib|gb|gib|bytes?|pages?|tokens?))"),
      pattern("\\b(?:images?|pdfs?|videos?|audios?) exceed(?:s|ed)? the api limit\\b"),
      pattern("\\ba request may include (?:one|\\d+) (?:images?|pdfs?|videos?|audios?)\\b"),
  };
  return patterns;
}

const std::vector<std::regex> &exclusions() {
  static const std::vector<std::regex> patterns = {
      pattern("^(throttling error|service unavailable):"),
      pattern("rate limit"),
      pattern("too many requests"),
      // Request-body byte caps are payload-too-large, not token overflow.
      pattern("\\brequest size exceeds the limit of\\b"),
      pattern("\\brequest bodies must be at most\\b"),
      // Cohere reports an output limit as "too many tokens"; compaction cannot fix it.
      pattern("max[_ ]tokens must be less than"),
      // Bedrock phrases throttling as "Too many tokens[, per day], please wait".
      pattern("too many tokens(?: per day)?, please wait"),
  };
  return patterns;
}

const std::regex &authText() { static const std::regex value = pattern("incorrect api key provided"); return value; }
const std::regex &rateLimitText() {
  static const std::regex value = pattern("rate increased too quickly|rate[-_\\s]?limit|too[_\\s]?many[_\\s]?requests");
  return value;
}
const std::regex &contentPolicyText() {
  static const std::regex value = pattern(
      "violating our usage policy|blocked by content filtering policy|content[-_\\s]?policy|"
      "rejected (?:as a result of our|by the) safety system|detected potentially unsafe or sensitive content|"
      "rejected in accordance with our terms of use|contains sensitive content");
  return value;
}
const std::regex &thinkingSignatureText() {
  static const std::regex value = pattern("invalid \\W?signature\\W? in \\W?thinking\\W? block");
  return value;
}
const std::regex &serverErrorText() {
  static const std::regex value = pattern(
      "\\b(?:try again|(?:please |you can )?retry (?:the |this |your )?request|try (?:the |this |your )?request again|"
      "(?:currently |temporarily )?at capacity|overloaded|temporarily unavailable|service[-_\\s]?unavailable|"
      "(?:server|internal)[-_\\s]?error|server (?:is )?busy|provider returned (?:an )?error|resource[-_\\s]?exhausted|"
      "upstream (?:connect|connection|request)|request buffer limit while retrying upstream)\\b");
  return value;
}
const std::regex &gatewayCodeLabel() { static const std::regex value("^[^:\\n]+: \\[([A-Za-z0-9_.-]+)\\]"); return value; }

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

bool endsWith(const std::string &text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// QUOTA_TEXT without the two lookbehinds C++'s ECMAScript grammar lacks.
bool quotaText(const std::string &text) {
  static const std::regex simple = pattern(
      "insufficient[-_\\s]?(?:quota|balance)|budget exceeded|usage limit|package has expired|"
      "plan does not yet include");
  if (std::regex_search(text, simple)) return true;

  // (?<!token_)quota[-_\s]?exceeded
  static const std::regex quota = pattern("quota[-_\\s]?exceeded");
  for (auto it = std::sregex_iterator(text.begin(), text.end(), quota); it != std::sregex_iterator(); ++it) {
    const std::size_t at = static_cast<std::size_t>(it->position(0));
    if (!endsWith(lowered(text.substr(0, at)), "token_")) return true;
  }

  // (?<!rate[-_\s]?)limit exhausted
  static const std::regex limit = pattern("limit exhausted");
  for (auto it = std::sregex_iterator(text.begin(), text.end(), limit); it != std::sregex_iterator(); ++it) {
    const std::size_t at = static_cast<std::size_t>(it->position(0));
    const std::string before = lowered(text.substr(0, at));
    const bool afterRate = endsWith(before, "rate") || endsWith(before, "rate-") || endsWith(before, "rate_") ||
                           endsWith(before, "rate ");
    if (!afterRate) return true;
  }
  return false;
}

std::optional<std::string> nonBlankString(const Json &value) {
  if (!value.is_string()) return std::nullopt;
  const std::string text = value.get<std::string>();
  for (const char character : text) {
    if (std::isspace(static_cast<unsigned char>(character)) == 0) return text;
  }
  return std::nullopt;
}

std::optional<std::string> messageAt(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end()) return std::nullopt;
  return nonBlankString(*found);
}

std::optional<std::string> errorMessage(const Json &value) {
  if (value.is_object()) return messageAt(value, "message");
  return nonBlankString(value);
}

std::optional<std::map<std::string, std::string>> headersOf(const std::optional<schema::HttpContext> &http) {
  if (!http) return std::nullopt;
  return http->headers;
}

template <class Reason>
Reason makeDetails(const ProviderFailure &input) {
  Reason reason;
  reason.message = input.message;
  reason.body = input.rawBody;
  reason.http = input.http;
  reason.cause = input.cause;
  if constexpr (requires { reason.code; }) {
    reason.code = utils::provider_codes::reportedCode(input.rawBody, headersOf(input.http));
  }
  return reason;
}

}  // namespace

bool isContextOverflowMessage(const std::string &message) {
  return !matchesAny(message, exclusions()) &&
         (matchesAny(message, contextOverflowPatterns()) || matches(noBodyStatus(), message));
}

std::optional<std::string> providerErrorMessage(const std::string &body) {
  Json root;
  try {
    root = utils::json::decodeJson(body);
  } catch (...) {
    return std::nullopt;
  }

  if (root.is_array()) {
    // Google/Vertex streaming endpoints wrap `{ error }` in a one-element array.
    if (root.size() != 1) return std::nullopt;
    const Json &item = root[0];
    if (!item.is_object()) return std::nullopt;
    const auto error = item.find("error");
    if (error == item.end() || !error->is_object()) return std::nullopt;
    return messageAt(*error, "message");
  }
  if (!root.is_object()) return std::nullopt;

  // Common error body layouts that carry a human-readable message, in priority order.
  if (const auto error = root.find("error"); error != root.end()) {
    if (auto message = errorMessage(*error)) return message;
  }
  if (auto message = messageAt(root, "message")) return message;
  if (auto message = messageAt(root, "Message")) return message;
  if (auto message = messageAt(root, "detail")) return message;
  if (const auto errors = root.find("errors"); errors != root.end() && errors->is_array() && !errors->empty()) {
    if (auto message = messageAt((*errors)[0], "message")) return message;
  }
  return std::nullopt;
}

schema::AIErrorReason classifyProviderFailure(const ProviderFailure &input) {
  const std::string body = input.rawBody.value_or("");
  std::vector<std::string> codes;
  const auto append = [&codes](std::vector<std::string> more) {
    for (auto &code : more) codes.push_back(std::move(code));
  };
  append(utils::provider_codes::providerCodes(input.data.value_or(Json())));
  append(utils::provider_codes::providerCodes(Json(body)));
  append(utils::provider_codes::providerCodes(Json(input.message)));
  {
    std::smatch label;
    if (std::regex_search(input.message, label, gatewayCodeLabel()) && label.size() > 1) {
      codes.push_back(label[1].str());
    }
  }
  {
    Json header;
    if (input.http) {
      const auto found = input.http->headers.find("x-amzn-errortype");
      if (found != input.http->headers.end()) header = found->second;
    }
    append(utils::provider_codes::awsErrorType(header));
  }
  for (auto &code : codes) {
    std::transform(code.begin(), code.end(), code.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  }
  const auto hasCode = [&codes](const char *code) {
    return std::find(codes.begin(), codes.end(), code) != codes.end();
  };

  // Scan the raw payload too: overflow phrases nested in a JSON body still classify.
  std::string text = input.message;
  if (!body.empty()) text += "\n" + body;
  const bool clientScoped = !input.status.has_value() || (*input.status >= 400 && *input.status < 500);
  const bool mediaStatus =
      !input.status.has_value() || *input.status == 400 || *input.status == 413 || *input.status == 422;

  if (mediaStatus && !hasCode("throttlingexception") &&
      (std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
         static const std::vector<std::string> limitCodes = {"too_many_images", "too_many_videos", "too_many_pdfs",
                                                             "too_many_audios"};
         return std::find(limitCodes.begin(), limitCodes.end(), code) != limitCodes.end();
       }) ||
       matchesAny(text, mediaLimitPatterns()))) {
    return makeDetails<schema::MediaLimit>(input);
  }

  // Byte-size failures come before context overflow so wrapped body caps trim media.
  if ((!input.status.has_value() || *input.status != 429) && !hasCode("throttlingexception") &&
      (hasCode("request_too_large") || hasCode("user_request_timeout") || matchesAny(text, payloadPatterns()))) {
    return makeDetails<schema::PayloadTooLarge>(input);
  }

  if (clientScoped &&
      (hasCode("context_length_exceeded") || hasCode("model_context_window_exceeded") ||
       ((!input.status.has_value() || *input.status != 429) && !hasCode("throttlingexception") &&
        isContextOverflowMessage(text)))) {
    return makeDetails<schema::ContextOverflow>(input);
  }

  if (input.status.has_value() && *input.status == 413) return makeDetails<schema::PayloadTooLarge>(input);

  if (clientScoped && (!input.status.has_value() || *input.status != 429) &&
      matches(thinkingSignatureText(), input.message)) {
    return makeDetails<schema::InvalidReasoning>(input);
  }

  if (std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
        static const std::vector<std::string> policyCodes = {
            "content_filter", "content_moderation", "responsibleaipolicyviolation", "content_policy_violation",
            "image_content_policy_violation", "cyber_policy", "refusal", "datainspectionfailed",
            "moderation_blocked", "imagine:content-moderated", "safety", "prohibited_content", "blocklist",
            "image_safety", "content_blocked", "sensitive_words_detected"};
        return std::find(policyCodes.begin(), policyCodes.end(), code) != policyCodes.end();
      }) ||
      (clientScoped && matches(contentPolicyText(), input.message))) {
    return makeDetails<schema::ContentFilter>(input);
  }

  if ((input.status.has_value() && *input.status == 402) ||
      std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
        static const std::vector<std::string> quotaCodes = {
            "insufficient_quota", "usage_not_included", "billing_error",  "gousagelimiterror",
            "budgetlimiterror",   "freeusagelimiterror", "freelimitgoactiveerror", "creditlimitexceeded"};
        return std::find(quotaCodes.begin(), quotaCodes.end(), code) != quotaCodes.end();
      }) ||
      (input.status.has_value() && *input.status == 429 && quotaText(text))) {
    schema::QuotaExceeded reason = makeDetails<schema::QuotaExceeded>(input);
    reason.retryAfterMs = input.retryAfterMs;
    return reason;
  }

  if ((input.status.has_value() && (*input.status == 401 || *input.status == 403)) ||
      std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
        static const std::vector<std::string> authCodes = {"authentication_error", "permission_error",
                                                           "permission_denied", "api_key_invalid"};
        return std::find(authCodes.begin(), authCodes.end(), code) != authCodes.end();
      }) ||
      (input.status.has_value() && *input.status == 400 && matches(authText(), text))) {
    return makeDetails<schema::Authentication>(input);
  }

  if ((input.status.has_value() && *input.status == 429) ||
      std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
        return code.find("rate_limit") != std::string::npos || code == "too_many_requests" ||
               code == "throttlingexception";
      }) ||
      matches(rateLimitText(), text)) {
    schema::RateLimit reason = makeDetails<schema::RateLimit>(input);
    reason.retryAfterMs = input.retryAfterMs;
    reason.rateLimit = input.rateLimit;
    return reason;
  }

  if ((input.status.has_value() && (*input.status == 408 || *input.status == 409 || *input.status >= 500)) ||
      ((!input.status.has_value() || *input.status < 400) &&
       ((!std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
           static const std::vector<std::string> invalidCodes = {"model_not_found", "invalid_prompt",
                                                                 "invalid_request", "invalid_request_error",
                                                                 "validationexception"};
           return std::find(invalidCodes.begin(), invalidCodes.end(), code) != invalidCodes.end();
         }) &&
         matches(serverErrorText(), text)) ||
        std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
          static const std::vector<std::string> serverCodes = {
              "api_error",      "internal_error",      "internalserverexception", "modelstreamerrorexception",
              "overloaded_error", "server_error",      "server_is_overloaded",    "slow_down",
              "serviceunavailableexception"};
          return std::find(serverCodes.begin(), serverCodes.end(), code) != serverCodes.end() ||
                 code.find("exhausted") != std::string::npos || code.find("unavailable") != std::string::npos;
        })))) {
    schema::Provider reason = makeDetails<schema::Provider>(input);
    reason.problem = schema::ProviderProblem::internal;
    reason.retryAfterMs = input.retryAfterMs;
    return reason;
  }

  if (std::any_of(codes.begin(), codes.end(), [](const std::string &code) {
        static const std::vector<std::string> invalidCodes = {"model_not_found", "invalid_prompt", "invalid_request",
                                                              "invalid_request_error", "validationexception"};
        return std::find(invalidCodes.begin(), invalidCodes.end(), code) != invalidCodes.end();
      })) {
    return makeDetails<schema::InvalidRequest>(input);
  }

  // Any remaining 4xx is a deterministic rejection of this request.
  if (input.status.has_value() && *input.status >= 400 && *input.status < 500) {
    return makeDetails<schema::InvalidRequest>(input);
  }

  schema::Provider reason = makeDetails<schema::Provider>(input);
  reason.problem = schema::ProviderProblem::unknown;
  return reason;
}

schema::AIError configurationError(const std::string &provider, const std::string &message) {
  schema::ProviderConfiguration reason;
  reason.provider = provider;
  reason.message = message;
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

}  // namespace lazycode::ai::provider_error
