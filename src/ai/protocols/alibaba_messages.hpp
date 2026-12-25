#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Anthropic Messages with Model Studio's thinking options.
namespace lazycode::ai::protocols::alibaba_messages {

using Json = lazycode::schema::Json;

struct Thinking {
  std::string type;
  std::optional<int64_t> budgetTokens;
  std::optional<int64_t> budget_tokens;

  bool operator==(const Thinking &) const = default;
};

struct Options {
  std::optional<std::string> effort;
  std::optional<Thinking> thinking;

  bool operator==(const Options &) const = default;
};

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input);

inline const std::vector<std::string> nativeKeys = {"effort", "thinking"};

route::LanguageProtocol protocol();

api::LanguageApi api();

}  // namespace lazycode::ai::protocols::alibaba_messages
