#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::mcp_errors {

// Kept free of the MCP SDK so modules that load at startup can match these
// errors without loading it.

struct NeedsAuthError {
  static constexpr std::string_view type = "MCP.NeedsAuthError";

  std::string server;
  std::string message;

  bool operator==(const NeedsAuthError &) const = default;
};

// A server's config can't be used as written, so it is never connected or
// offered for sign-in.
struct InvalidConfigError {
  static constexpr std::string_view type = "MCP.InvalidConfigError";

  std::string server;
  std::string message;

  bool operator==(const InvalidConfigError &) const = default;
};

// Why connecting the same way again would fail the same way: `answered` means
// the server was reached but refused or broke the handshake, so only different
// connect options might succeed; `missing` means the server isn't there.
enum class Refusal { answered, missing };
std::string_view toString(Refusal value);

struct ConnectError {
  static constexpr std::string_view type = "MCP.ConnectError";

  std::string server;
  std::string message;
  std::optional<Refusal> refusal;

  bool operator==(const ConnectError &) const = default;
};

// A legacy Streamable HTTP server no longer recognizes this connection's
// session; the lifecycle reconnects.
struct SessionExpiredError {
  static constexpr std::string_view type = "MCP.SessionExpiredError";

  std::string server;

  std::string message() const;

  bool operator==(const SessionExpiredError &) const = default;
};

// A request still in flight when the reconnect after a session expiry closed
// its client. It had been sent, so unlike an expiry the server may have acted
// on it.
struct RequestInterruptedError {
  static constexpr std::string_view type = "MCP.RequestInterruptedError";

  std::string server;

  std::string message() const;

  bool operator==(const RequestInterruptedError &) const = default;
};

// A request whose response stream ended before its reply arrived, and which
// could not be resumed. It had been sent, so the server may have acted on it,
// and another connection would not get the reply either.
struct ReplyLostError {
  static constexpr std::string_view type = "MCP.ReplyLostError";

  std::string server;

  std::string message() const;

  bool operator==(const ReplyLostError &) const = default;
};

// A skill file the server served doesn't match its entry: not listed, or a
// different size, digest or frontmatter.
enum class SkillCheck { unlisted, size, digest, frontmatter };
std::string_view toString(SkillCheck value);

struct SkillMismatchError {
  static constexpr std::string_view type = "McpClient.SkillMismatchError";

  std::string uri;
  SkillCheck check = SkillCheck::unlisted;
  std::string message;

  bool operator==(const SkillMismatchError &) const = default;
};

}  // namespace lazycode::schema::mcp_errors

namespace lazycode::schema {

template <>
struct Codec<mcp_errors::Refusal> {
  static mcp_errors::Refusal decode(const Json &value);
  static Json encode(mcp_errors::Refusal value);
};

template <>
struct Codec<mcp_errors::NeedsAuthError> {
  static mcp_errors::NeedsAuthError decode(const Json &value);
  static Json encode(const mcp_errors::NeedsAuthError &value);
};

template <>
struct Codec<mcp_errors::InvalidConfigError> {
  static mcp_errors::InvalidConfigError decode(const Json &value);
  static Json encode(const mcp_errors::InvalidConfigError &value);
};

template <>
struct Codec<mcp_errors::ConnectError> {
  static mcp_errors::ConnectError decode(const Json &value);
  static Json encode(const mcp_errors::ConnectError &value);
};

template <>
struct Codec<mcp_errors::SessionExpiredError> {
  static mcp_errors::SessionExpiredError decode(const Json &value);
  static Json encode(const mcp_errors::SessionExpiredError &value);
};

template <>
struct Codec<mcp_errors::RequestInterruptedError> {
  static mcp_errors::RequestInterruptedError decode(const Json &value);
  static Json encode(const mcp_errors::RequestInterruptedError &value);
};

template <>
struct Codec<mcp_errors::ReplyLostError> {
  static mcp_errors::ReplyLostError decode(const Json &value);
  static Json encode(const mcp_errors::ReplyLostError &value);
};

template <>
struct Codec<mcp_errors::SkillCheck> {
  static mcp_errors::SkillCheck decode(const Json &value);
  static Json encode(mcp_errors::SkillCheck value);
};

template <>
struct Codec<mcp_errors::SkillMismatchError> {
  static mcp_errors::SkillMismatchError decode(const Json &value);
  static Json encode(const mcp_errors::SkillMismatchError &value);
};

}  // namespace lazycode::schema
