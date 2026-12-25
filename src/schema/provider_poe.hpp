#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::schema::provider_poe {

inline constexpr std::string_view integrationID = "poe";
inline constexpr std::string_view methodID = "browser";
inline constexpr std::string_view clientID = "client_728290227fc048cc9262091a1ea197ea";
inline constexpr std::string_view issuer = "https://poe.com";
inline constexpr int64_t maxExpiry = 8640000000000000LL;

// URLSearchParams-style first-value map.
using QueryParams = std::map<std::string, std::string>;

std::optional<QueryParams> queryParamsFromUrl(std::string_view url);

// Callback validation result: nullopt is valid; otherwise the error message.
std::optional<std::string> callbackError(const QueryParams &params, const std::string &state);

// Whether a callback should show the cancelled page: state and issuer checks
// pass and the error is access_denied.
bool cancelled(const QueryParams &params, const std::string &state);

struct Token {
  std::string apiKey;
  // Present when api_key_expires_in was an integer >= 0; null/absent maps to no expiry.
  std::optional<double> apiKeyExpiresIn;

  bool operator==(const Token &) const = default;
};

std::optional<Token> parseToken(const Json &value);
std::optional<Token> parseTokenText(std::string_view body);

// Computes the credential expiry from a decoded token. With no expiry value
// uses the max expiry; otherwise now + seconds * 1000 must be a safe integer
// not past maxExpiry.
lazycode::Result<int64_t, std::string> computeExpiry(const Token &token, int64_t nowMillis);

// Error text for a non-2xx token exchange response; detail is used only when
// it does not leak the authorization code or verifier.
std::string tokenExchangeError(int status, std::string_view body, const std::string &code,
                               const std::string &verifier);

// OAuth authorize URL with the exact query parameter order.
std::string authorizeUrl(const std::string &redirectUri, const std::string &state, const std::string &challenge);

}  // namespace lazycode::schema::provider_poe
