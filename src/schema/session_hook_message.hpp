#pragma once

#include "schema/codec.hpp"

namespace lazycode::schema::session_hook_message {

// Hooks see provider metadata as `providerMetadata`, its name before the AI
// package called it `native`. The message's own and each content part's
// `native` key is renamed; all other fields, including stored `metadata`, are
// preserved.
Json toHook(const Json &message);

// Back to `native`: the hook's `native` if it set that key, otherwise
// `providerMetadata`.
Json fromHook(const Json &message);

}  // namespace lazycode::schema::session_hook_message
