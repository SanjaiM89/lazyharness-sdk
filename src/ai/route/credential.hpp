#pragma once

#include <optional>
#include <string>

#include "ai/auth_source.hpp"
#include "ai/route/auth.hpp"
#include "ai/secret.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

namespace lazycode::ai::route::credential {

// The auth a request sends: the call's own key, else the model's source, sent
// as the API's key header says (Authorization: Bearer when the API names none).
auth::Definition resolve(const std::optional<auth::Authentication> &api, const auth_source::Source &source,
                         const std::optional<ApiKeyInput> &key = std::nullopt);

// The resolved API key for a request: the call's own key, else the model's key
// or environment variable. Nullopt when no key is configured or the provider
// uses non-key auth.
lazycode::Result<std::optional<std::string>, schema::AIError> resolveApiKey(
    const auth_source::Source &source, const std::optional<ApiKeyInput> &key = std::nullopt);

}  // namespace lazycode::ai::route::credential
