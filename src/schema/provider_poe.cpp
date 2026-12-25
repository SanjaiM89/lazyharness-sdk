#include "schema/provider_poe.hpp"

#include <cmath>

#include "util/url.hpp"

namespace lazycode::schema::provider_poe {

namespace {

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

// Approximates Schema.Trim for the token field.
std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && isSpace(value[begin])) ++begin;
  while (end > begin && isSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

bool hasWhitespace(std::string_view value) {
  for (const char character : value) {
    if (isSpace(character)) return true;
  }
  return false;
}

std::optional<std::string> param(const QueryParams &params, const std::string &key) {
  const auto found = params.find(key);
  if (found == params.end()) return std::nullopt;
  return found->second;
}

std::optional<std::string> nonEmptyString(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  const std::string value = found->get<std::string>();
  if (value.empty()) return std::nullopt;
  return value;
}

}  // namespace

std::optional<QueryParams> queryParamsFromUrl(std::string_view url) {
  const auto parsed = lazycode::util::Url::parse(url);
  if (!parsed) return std::nullopt;
  QueryParams params;
  for (const auto &[key, value] : parsed->searchParams()) {
    if (!params.contains(key)) params.emplace(key, value);
  }
  return params;
}

std::optional<std::string> callbackError(const QueryParams &params, const std::string &state) {
  const auto receivedState = param(params, "state");
  if (!receivedState || *receivedState != state) return "Invalid OAuth state";
  const auto receivedIssuer = param(params, "iss");
  if (receivedIssuer && *receivedIssuer != issuer) return "Invalid OAuth issuer";
  if (params.contains("error")) {
    std::string detail = param(params, "error_description").value_or("");
    if (detail.empty()) detail = param(params, "error").value_or("");
    if (detail.empty()) detail = "Authorization denied";
    if (detail.find(state) != std::string::npos) return "Poe authorization failed";
    return detail;
  }
  const auto code = param(params, "code");
  if (code && !trim(*code).empty()) return std::nullopt;
  return "Missing authorization code";
}

bool cancelled(const QueryParams &params, const std::string &state) {
  const auto receivedState = param(params, "state");
  const auto receivedIssuer = param(params, "iss");
  const auto error = param(params, "error");
  return receivedState && *receivedState == state && (!receivedIssuer || *receivedIssuer == issuer) && error &&
         *error == "access_denied";
}

std::optional<Token> parseToken(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  const auto rawKey = value.find("api_key");
  if (rawKey == value.end() || !rawKey->is_string()) return std::nullopt;
  Token token;
  token.apiKey = trim(rawKey->get<std::string>());
  if (token.apiKey.empty() || hasWhitespace(token.apiKey)) return std::nullopt;

  const auto rawExpiry = value.find("api_key_expires_in");
  if (rawExpiry == value.end() || rawExpiry->is_null()) return token;
  if (!rawExpiry->is_number()) return std::nullopt;
  const double seconds = rawExpiry->get<double>();
  if (!std::isfinite(seconds) || seconds < 0 || std::floor(seconds) != seconds) return std::nullopt;
  token.apiKeyExpiresIn = seconds;
  return token;
}

std::optional<Token> parseTokenText(std::string_view body) {
  const Json parsed = Json::parse(body.begin(), body.end(), nullptr, false);
  if (parsed.is_discarded()) return std::nullopt;
  return parseToken(parsed);
}

lazycode::Result<int64_t, std::string> computeExpiry(const Token &token, int64_t nowMillis) {
  if (!token.apiKeyExpiresIn) return lazycode::Result<int64_t, std::string>::ok(maxExpiry);
  const long double seconds = static_cast<long double>(*token.apiKeyExpiresIn);
  const long double expires = static_cast<long double>(nowMillis) + seconds * 1000.0L;
  const long double safeLimit = 9007199254740991.0L;
  if (!std::isfinite(seconds) || std::floor(seconds) != seconds || seconds < 0 ||
      !std::isfinite(expires) || std::floor(expires) != expires || std::fabs(expires) > safeLimit ||
      expires > static_cast<long double>(maxExpiry)) {
    return lazycode::Result<int64_t, std::string>::err("Invalid Poe API key expiry");
  }
  return lazycode::Result<int64_t, std::string>::ok(static_cast<int64_t>(expires));
}

std::string tokenExchangeError(int status, std::string_view body, const std::string &code,
                               const std::string &verifier) {
  const Json parsed = Json::parse(body.begin(), body.end(), nullptr, false);
  std::string detail;
  if (!parsed.is_discarded() && parsed.is_object()) {
    if (const auto description = nonEmptyString(parsed, "error_description")) {
      detail = *description;
    } else if (const auto error = nonEmptyString(parsed, "error")) {
      detail = *error;
    }
  }
  const std::string statusText = std::to_string(status);
  if (!detail.empty() && detail.find(code) == std::string::npos && detail.find(verifier) == std::string::npos) {
    return "Poe token exchange failed: " + detail;
  }
  return "Poe token exchange failed (" + statusText + ")";
}

std::string authorizeUrl(const std::string &redirectUri, const std::string &state, const std::string &challenge) {
  auto url = lazycode::util::Url::parse("https://poe.com/oauth/authorize");
  if (!url) return {};
  url->setSearchParam("response_type", "code");
  url->setSearchParam("client_id", std::string(clientID));
  url->setSearchParam("redirect_uri", redirectUri);
  url->setSearchParam("scope", "apikey:create");
  url->setSearchParam("code_challenge", challenge);
  url->setSearchParam("code_challenge_method", "S256");
  url->setSearchParam("state", state);
  return url->href();
}

}  // namespace lazycode::schema::provider_poe
