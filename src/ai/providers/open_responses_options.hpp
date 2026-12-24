#pragma once

#include "ai/schema/options.hpp"

// Defaults shared by providers that speak the OpenAI Responses API.
namespace lazycode::ai::providers::open_responses_options {

// Responses hosts run stateless: nothing stored, reasoning carried forward
// encrypted.
const schema::RequestOptions &statelessResponses();

}  // namespace lazycode::ai::providers::open_responses_options
