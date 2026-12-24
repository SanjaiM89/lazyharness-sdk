#pragma once

#include <optional>
#include <string>

#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

// Defaults for OpenAI's providers: stateless storage plus GPT-5 reasoning defaults.
namespace lazycode::ai::providers::openai_options {

// The GPT-5 default reasoning effort and summary, unless the model marks
// reasoning unsupported or is a chat/pro variant.
std::optional<schema::NativeOptions> gpt5DefaultOptions(std::string modelID,
                                                        const std::optional<schema::Capabilities> &capabilities);
std::optional<schema::NativeOptions> openAIDefaultOptions(std::string modelID,
                                                          const std::optional<schema::Capabilities> &capabilities);

}  // namespace lazycode::ai::providers::openai_options
