#pragma once

#include <functional>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/wire.hpp"
#include "ai/route/request.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Anthropic Messages adjusted for Meta's hosted tools: tool-result videos are
// hoisted after the tool results and Meta's web_search tool declaration is
// rewritten to its Messages shape.
namespace lazycode::ai::protocols::meta_messages {

using Json = lazycode::schema::Json;

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(
    const route::Request &request,
    const std::function<asio::awaitable<lazycode::Result<Json, schema::AIError>>(const route::Request &)> &base);

route::LanguageProtocol protocol();

// Anthropic Messages with Meta's hosted tools; no auth headers of its own.
api::LanguageApi api();

}  // namespace lazycode::ai::protocols::meta_messages
