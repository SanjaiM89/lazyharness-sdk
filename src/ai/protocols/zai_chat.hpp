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
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Z.AI's Chat Completions dialect.
namespace lazycode::ai::protocols::zai_chat {

using Json = lazycode::schema::Json;

struct Thinking {
  std::optional<std::string> type;
  // False retains historical reasoning; omission preserves the endpoint's default.
  std::optional<bool> clear_thinking;

  bool operator==(const Thinking &) const = default;
};

struct ResponseFormat {
  std::string type;

  bool operator==(const ResponseFormat &) const = default;
};

struct Options {
  std::optional<std::string> reasoningEffort;
  std::optional<Thinking> thinking;
  std::optional<bool> toolStream;
  std::optional<bool> doSample;
  std::optional<ResponseFormat> responseFormat;
  std::optional<std::string> requestID;
  std::optional<std::string> userID;

  bool operator==(const Options &) const = default;
};

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input);

inline const std::vector<std::string> nativeKeys = {"reasoningEffort", "thinking",    "toolStream", "doSample",
                                                   "responseFormat",  "requestID",   "userID"};

schema::LanguageModelCompatibility compatibility();

schema::Capabilities capabilities();

route::LanguageProtocol protocol();

api::LanguageApi api();

}  // namespace lazycode::ai::protocols::zai_chat
