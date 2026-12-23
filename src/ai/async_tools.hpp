#pragma once

#include <vector>

#include "ai/route/request.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"

// An async call gets a `running` result where an ordinary call's result would
// be, and its final result in a later tool message. A route whose protocol and
// model both take that sends it as is. Every other route gets the history an
// ordinary call would have left, so switching models mid-session keeps the
// history valid.
namespace lazycode::ai::async_tools {

// Whether the request's route sends async tools: its protocol lowers them and
// its model takes them.
bool asyncToolsEnabled(const route::Request &request);

// The request as its route sends it: unchanged where async tools are enabled,
// folded into ordinary calls elsewhere.
route::Request applyAsyncTools(const route::Request &request);

}  // namespace lazycode::ai::async_tools
