#pragma once

#include <asio.hpp>

#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>

#include "schema/agent.hpp"
#include "schema/automation.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"
#include "schema/tool.hpp"
#include "util/result.hpp"

namespace lazycode::schema::tool {

using CallResult = lazycode::Result<Result, Error>;

// Calls other tools from inside a tool call, with the same checks, execute
// hooks and permission rules as a call the model makes.
struct Calls {
  std::function<asio::awaitable<CallResult>(const std::string &name, const Json &input)> call;
};

struct AutomationRef {
  automation::ID id;

  bool operator==(const AutomationRef &) const = default;
};

// Everything a tool sees about the call it runs.
struct Context {
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  CallID id;
  std::function<void(const Metadata &update)> progress;
  // Set when the user asks the call to stop; a tool checks or awaits it.
  std::optional<std::stop_token> cancel;
  // True when the tool is invoked from inside Code Mode (`execute`).
  bool codemode = false;
  // Set when an automation's code makes the call.
  std::optional<AutomationRef> automation;
  Calls tool;
};

struct Namespace {
  std::string name;
  std::string description;

  bool operator==(const Namespace &) const = default;
};

// A runtime value contract. Upstream accepts an Effect Schema codec, a
// Standard Schema value or a JSON Schema document; C++ codecs are templates,
// so the runtime form is a type-erased decode/encode pair.
struct ValueSchema {
  std::function<lazycode::Result<Json, DecodeError>(const Json &)> decode;
  std::function<Json(const Json &)> encode;

  template <class T>
  static ValueSchema of() {
    return ValueSchema{
        [](const Json &value) -> lazycode::Result<Json, DecodeError> {
          auto decoded = ::lazycode::schema::decode<T>(value);
          if (!decoded) return lazycode::Result<Json, DecodeError>::err(decoded.error());
          return lazycode::Result<Json, DecodeError>::ok(::lazycode::schema::encode<T>(decoded.value()));
        },
        [](const Json &value) { return ::lazycode::schema::encode<T>(::lazycode::schema::decodeSync<T>(value)); },
    };
  }
};

struct CodemodeOptions {
  std::optional<bool> pinned;
  std::optional<std::string> description;
  std::optional<ValueSchema> input;
  std::optional<ValueSchema> output;
  // Safe to interrupt at a Code Mode suspend and run again on resume with the
  // same key.
  std::optional<bool> idempotent;
};

struct Options {
  // Upstream calls this `namespace`.
  std::optional<std::string> nameSpace;
  std::optional<std::string> permission;
  std::optional<std::variant<bool, CodemodeOptions>> codemode;
  // Deprecated upstream in favour of `codemode.pinned`.
  std::optional<bool> pinned;
};

struct DurableOptions {
  std::function<asio::awaitable<lazycode::Result<Json, Error>>(const Json &input, const Context &context)> start;
  std::function<asio::awaitable<CallResult>(const Json &data, const Context &context)> wait;
  std::function<asio::awaitable<lazycode::Result<void, Error>>(const Json &data, const Context &context)> cancel;
};

using Execute = std::function<asio::awaitable<CallResult>(const Json &input, const Context &context)>;

// An execute plus its Code Mode markers: idempotent, or backed by durable
// phases. Upstream attaches these as symbol properties on the function; C++
// carries them beside it.
struct ExecuteHandle {
  Execute execute;
  bool idempotent = false;
  std::optional<DurableOptions> durable;

  ExecuteHandle() = default;
  template <class F, class = std::enable_if_t<std::is_convertible_v<F, Execute>>>
  ExecuteHandle(F &&run) : execute(std::forward<F>(run)) {}

  // A direct call: a durable handle runs start then wait, cancelling started
  // work when wait fails or is interrupted.
  asio::awaitable<CallResult> operator()(const Json &input, const Context &context) const;
};

// An execute safe to interrupt at a Code Mode suspend and run again on resume
// with the same key.
ExecuteHandle idempotent(ExecuteHandle execute);

// A direct call runs start then wait; a Code Mode call runs the phases
// durably, detached across a suspend.
ExecuteHandle durable(DurableOptions options);

bool isIdempotent(const ExecuteHandle &execute);

// The phases of a durable execute, or nullopt for any other.
std::optional<DurableOptions> durablePhases(const ExecuteHandle &execute);

struct Info {
  std::string name;
  ValueSchema input;
  std::optional<Freeform> freeform;
  std::string description;
  ExecuteHandle execute;
  std::optional<ValueSchema> output;
  std::optional<Options> options;
};

}  // namespace lazycode::schema::tool
