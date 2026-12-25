#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/form.hpp"

namespace lazycode::schema::provider_cloudflare {

inline constexpr std::string_view workersProviderID = "cloudflare-workers-ai";
inline constexpr std::string_view workersNativePackage = "@opencode/ai/providers/cloudflare-workers-ai";
inline constexpr std::string_view gatewayProviderID = "cloudflare-ai-gateway";

// `typeof options[key] === "string" ? options[key] : undefined`.
std::optional<std::string> stringOption(const Json &options, const std::string &key);

// Configured accountId string (including empty) ?? environment account ID.
std::optional<std::string> resolveAccountId(const Json &options, const std::optional<std::string> &envAccountId);

std::string workersEndpoint(const std::string &accountId);

form::StringField workersAccountField();

// Key-method form shown when neither a configured baseURL nor an account ID
// from config/environment is available.
std::optional<form::Fields> workersForm(const Json &configured,
                                        const std::optional<std::string> &envAccountId);

// Provider-transform result. Nullopt means the provider is left unchanged:
// a configured baseURL string, or no truthy account ID when resolving
// configured settings overlayed with login metadata.
std::optional<Json> workersSettings(const Json &providerSettings, const Json &loginSettings,
                                    const std::optional<std::string> &package,
                                    const std::optional<std::string> &envAccountId);

form::StringField gatewayAccountField();
form::StringField gatewayGatewayField();

// Key-method form fields still requested after environment and configured
// values are considered. Nullopt means no form is registered.
std::optional<form::Fields> gatewayForm(const Json &configured,
                                        const std::optional<std::string> &envAccountId,
                                        const std::optional<std::string> &envGatewayId);

// Provider-transform result. Nullopt means no update: environment and login
// provide nothing, or the provider already has a configured baseURL string.
// Otherwise environment IDs are merged first, then configured settings, then
// login metadata (later objects win).
std::optional<Json> gatewaySettings(const Json &providerSettings, const Json &loginSettings,
                                    const std::optional<std::string> &envAccountId,
                                    const std::optional<std::string> &envGatewayId);

}  // namespace lazycode::schema::provider_cloudflare
