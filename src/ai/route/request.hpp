#pragma once

#include "ai/model.hpp"
#include "ai/schema/messages.hpp"

namespace lazycode::ai::route {

// The request the route layer works with: the common LLM request over the
// port's one model record.
using Request = schema::LLMRequest<model::Model>;

}  // namespace lazycode::ai::route
