#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "util/result.hpp"

// Shared Cloudflare AI Gateway and Workers AI host helpers.
namespace lazycode::ai::providers::cloudflare_shared {

struct AccountURL {
  std::optional<std::string> accountId;
  std::optional<std::string> baseURL;
};

// Environment variables Cloudflare AI Gateway reads its token from.
inline constexpr std::array<std::string_view, 2> gatewayAuthEnvVars = {
    "CLOUDFLARE_API_TOKEN", "CF_AIG_TOKEN"};

// Environment variables Cloudflare Workers AI reads its key from.
inline constexpr std::array<std::string_view, 3> workersAIAuthEnvVars = {
    "CLOUDFLARE_API_KEY", "CLOUDFLARE_WORKERS_AI_TOKEN", "CLOUDFLARE_API_TOKEN"};

// The account ID, or the error a request gets without one.
lazycode::Result<std::string, schema::AIError> accountId(const AccountURL &input, const std::string &provider,
                                                         const std::string &name);

// The OpenAI-compatible `/ai/v1` base: `baseURL`, else the account's.
lazycode::Result<std::string, schema::AIError> baseURL(const AccountURL &input, const std::string &provider,
                                                       const std::string &name);

// The Run API (`/ai/run`) next to the `/ai/v1` base.
lazycode::Result<std::string, schema::AIError> runBaseURL(const AccountURL &input, const std::string &provider,
                                                          const std::string &name);

// Workers AI validates assistant content as a string and rejects the null Chat
// sends on a replayed tool-call-only message.
schema::LanguageModelCompatibility workersAICompatibility();

// The AI Gateway routes Workers AI models under a `workers-ai/` prefix.
schema::LanguageModelCompatibility gatewayCompatibility(const std::string &modelID);

}  // namespace lazycode::ai::providers::cloudflare_shared
