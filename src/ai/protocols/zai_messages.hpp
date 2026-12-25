#pragma once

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

// Anthropic Messages with Z.AI's thinking options.
namespace lazycode::ai::protocols::zai_messages {

using Json = lazycode::schema::Json;

struct Thinking {
  std::string type;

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

}  // namespace lazycode::ai::protocols::zai_messages
