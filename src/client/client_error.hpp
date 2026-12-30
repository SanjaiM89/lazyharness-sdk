#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::client::client_error {

// Failure classification shared by the generated Promise and Effect clients.
enum class Reason {
  transport,
  unexpectedStatus,
  unsupportedContentType,
  malformedResponse,
  sseEventTooLarge,
};

std::string_view toString(Reason value);
std::optional<Reason> reasonFromString(std::string_view value);

// A thrown value attached as Error.cause. When the cause is an Error, message
// holds its text so the ClientError message can fall back to it.
struct Cause {
  schema::Json value = nullptr;
  std::optional<std::string> message;

  bool operator==(const Cause &) const = default;
};

struct Options {
  // Absent is upstream undefined or null: fall back to the cause message.
  std::optional<std::string> detail;
  std::optional<Cause> cause;

  bool operator==(const Options &) const = default;
};

// The generated Promise client ClientError. Its message is the reason alone,
// or "<reason>: <detail>" when a non-empty detail is available.
struct PromiseError {
  static constexpr std::string_view name = "ClientError";

  Reason reason = Reason::transport;
  std::string message;
  std::optional<Cause> cause;

  PromiseError() = default;
  explicit PromiseError(Reason reason, Options options = {});

  bool operator==(const PromiseError &) const = default;
};

// The generated Effect client ClientError:
// Schema.TaggedError<ClientError>()("ClientError", { cause: Schema.Defect() }).
// Schema.Defect is modeled as an opaque JSON value.
struct TaggedError {
  static constexpr std::string_view tag = "ClientError";

  schema::Json cause = nullptr;

  bool operator==(const TaggedError &) const = default;
};

}  // namespace lazycode::client::client_error

namespace lazycode::schema {

template <>
struct Codec<lazycode::client::client_error::TaggedError> {
  static lazycode::client::client_error::TaggedError decode(const Json &value);
  static Json encode(const lazycode::client::client_error::TaggedError &value);
};

}  // namespace lazycode::schema
