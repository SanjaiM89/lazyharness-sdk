#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "ai/claude_agent/error.hpp"
#include "ai/claude_agent/usage.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/finish.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::stream {

using Json = lazycode::schema::Json;

struct ResponseMetadata {
  std::string id;
  std::string modelId;

  bool operator==(const ResponseMetadata &) const = default;
};

struct TextStart {
  std::string id;

  bool operator==(const TextStart &) const = default;
};

struct TextDelta {
  std::string id;
  std::string delta;

  bool operator==(const TextDelta &) const = default;
};

struct TextEnd {
  std::string id;
  std::optional<Json> providerMetadata;

  bool operator==(const TextEnd &) const = default;
};

struct ReasoningStart {
  std::string id;

  bool operator==(const ReasoningStart &) const = default;
};

struct ReasoningDelta {
  std::string id;
  std::string delta;

  bool operator==(const ReasoningDelta &) const = default;
};

struct ReasoningEnd {
  std::string id;
  std::optional<Json> providerMetadata;

  bool operator==(const ReasoningEnd &) const = default;
};

struct ToolCall {
  std::string toolCallId;
  std::string toolName;
  std::string input;
  std::optional<Json> providerMetadata;

  bool operator==(const ToolCall &) const = default;
};

struct Finish {
  schema::FinishDetails finishReason;
  usage::Snapshot usage;
  std::optional<Json> providerMetadata;

  bool operator==(const Finish &) const = default;
};

struct Error {
  // Limited failures are typed as an AIError quota; other failures stay as the
  // terminal Claude Agent failure.
  std::variant<error::Failure, schema::AIError> error;

  bool operator==(const Error &) const = default;
};

using Part =
    std::variant<ResponseMetadata, TextStart, TextDelta, TextEnd, ReasoningStart, ReasoningDelta, ReasoningEnd, ToolCall,
                 Finish, Error>;

// The upstream stream-part discriminator (`response-metadata`, `text-start`, ...).
std::string_view type(const Part &part);

// The error text a consumer would print for an error part.
std::string message(const Error &part);

class Converter {
 public:
  explicit Converter(std::vector<std::string> tools = {}, error::Options options = {});

  std::vector<Part> operator()(const Json &message);

 private:
  std::optional<Json> finishMetadata() const;

  std::vector<std::string> tools_;
  usage::Accumulator usage_;
  error::Driver failure_;
  std::set<std::string> streamed_;
  std::map<int, std::string> blocks_;
  std::string messageID_;
  bool calledTools_ = false;
  std::optional<Json> metadata_;
  std::optional<Json> rateLimit_;
};

Converter make(std::vector<std::string> tools = {}, error::Options options = {});

}  // namespace lazycode::ai::claude_agent::stream
