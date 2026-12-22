#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/session_id.hpp"
#include "schema/workspace_id.hpp"
#include "util/result.hpp"

namespace lazycode::schema::automation {

// An "aut_" prefixed automation identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();

// Milliseconds in a duration string, or nullopt when it is not one.
std::optional<double> durationMillis(std::string_view value);

// A duration such as "90 seconds", "5 minutes" or "2 hours".
using DurationString = std::string;

// Epoch milliseconds.
using DateTimeUtcFromMillis = double;
using NonNegativeInt = int64_t;

struct At {
  std::string at;
  std::optional<std::string> tz;

  bool operator==(const At &) const = default;
};

struct Every {
  DurationString every;
  std::optional<std::string> tz;

  bool operator==(const Every &) const = default;
};

struct Cron {
  std::string cron;
  std::optional<std::string> tz;

  bool operator==(const Cron &) const = default;
};

struct Event {
  std::string server;
  std::string event;
  std::optional<std::map<std::string, Json>> args;

  bool operator==(const Event &) const = default;
};

using Trigger = std::variant<At, Every, Cron, Event>;

// A model written "providerID/modelID", or "providerID/modelID#variant".
bool isValidModelRef(std::string_view value);

struct SessionTarget {
  session_id::SessionID session;

  bool operator==(const SessionTarget &) const = default;
};

struct SubagentTarget {
  agent::ID subagent;
  std::optional<std::string> model;

  bool operator==(const SubagentTarget &) const = default;
};

// Where a prompt action goes: an existing Session, or a new child of the
// creating Session with an agent on every run.
using Target = std::variant<SessionTarget, SubagentTarget>;

struct PromptAction {
  std::string prompt;
  Target to;

  bool operator==(const PromptAction &) const = default;
};

struct CodeAction {
  std::string code;
  std::optional<Json> args;

  bool operator==(const CodeAction &) const = default;
};

struct ShellAction {
  std::string command;

  bool operator==(const ShellAction &) const = default;
};

using Action = std::variant<PromptAction, CodeAction, ShellAction>;

enum class Status { active, paused, done };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

enum class Outcome { fired, late, skipped, disabled, failed, expired };
std::string_view toString(Outcome value);
std::optional<Outcome> outcomeFromString(std::string_view value);

struct Info {
  ID id;
  std::string name;
  project_id::ProjectID projectID;
  std::optional<session_id::SessionID> sessionID;
  std::string directory;
  Trigger trigger;
  std::string tz;
  Action action;
  std::optional<DateTimeUtcFromMillis> expires;
  Status status = Status::active;
  std::optional<DateTimeUtcFromMillis> nextDueAt;
  NonNegativeInt runCount = 0;
  std::optional<DateTimeUtcFromMillis> lastRunAt;
  std::optional<Outcome> lastOutcome;
  std::optional<std::string> lastOutput;
  std::optional<DurationString> timeout;
  std::optional<bool> running;
  std::optional<Json> state;
  struct Time {
    DateTimeUtcFromMillis created = 0;
    DateTimeUtcFromMillis updated = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Info &) const = default;
};

struct PromptActionInput {
  std::string prompt;
  std::optional<Target> to;

  bool operator==(const PromptActionInput &) const = default;
};

struct CodeActionInput {
  std::string code;
  std::optional<Json> args;

  bool operator==(const CodeActionInput &) const = default;
};

struct ShellActionInput {
  std::string command;

  bool operator==(const ShellActionInput &) const = default;
};

using ActionInput = std::variant<PromptActionInput, CodeActionInput, ShellActionInput>;

struct Request {
  std::string name;
  Trigger trigger;
  ActionInput action;
  std::optional<std::string> expires;
  std::optional<std::string> timeout;
  std::optional<Json> state;

  bool operator==(const Request &) const = default;
};

struct CreateInput {
  std::optional<session_id::SessionID> sessionID;
  std::optional<std::string> directory;
  std::string name;
  Trigger trigger;
  ActionInput action;
  std::optional<std::string> expires;
  std::optional<std::string> timeout;
  std::optional<Json> state;

  bool operator==(const CreateInput &) const = default;
};

// A string, or the literal false to remove the value.
using StringOrFalse = std::variant<std::string, bool>;

struct Update {
  std::optional<std::string> name;
  std::optional<Trigger> trigger;
  std::optional<ActionInput> action;
  std::optional<StringOrFalse> expires;
  std::optional<StringOrFalse> timeout;
  std::optional<Json> state;

  bool operator==(const Update &) const = default;
};

struct UpdateInput {
  ID id;
  std::optional<std::string> name;
  std::optional<Trigger> trigger;
  std::optional<ActionInput> action;
  std::optional<StringOrFalse> expires;
  std::optional<StringOrFalse> timeout;
  std::optional<Json> state;

  bool operator==(const UpdateInput &) const = default;
};

struct SendTarget {
  agent::ID subagent;
  std::optional<std::string> model;

  bool operator==(const SendTarget &) const = default;
};

struct Send {
  std::string prompt;
  std::optional<SendTarget> to;

  bool operator==(const Send &) const = default;
};

struct CodeResult {
  std::optional<Json> state;
  std::optional<bool> done;
  std::optional<Send> send;

  bool operator==(const CodeResult &) const = default;
};

// Code Mode represents a program that returns nothing as JSON null. Unknown
// keys are rejected rather than stripped.
Result<std::optional<CodeResult>, DecodeError> decodeCodeResult(const Json &value);

// The child Session a { subagent } run starts, derived from the run so a retry
// adopts it instead of starting another.
session_id::SessionID runSessionID(const ID &id, int64_t run);

// Whether a Session is a { subagent } run's child.
bool isRunSession(std::string_view sessionID);

}  // namespace lazycode::schema::automation

namespace lazycode::schema {

template <>
struct Codec<automation::Trigger> {
  static automation::Trigger decode(const Json &value);
  static Json encode(const automation::Trigger &value);
};

template <>
struct Codec<automation::Target> {
  static automation::Target decode(const Json &value);
  static Json encode(const automation::Target &value);
};

template <>
struct Codec<automation::Action> {
  static automation::Action decode(const Json &value);
  static Json encode(const automation::Action &value);
};

template <>
struct Codec<automation::Status> {
  static automation::Status decode(const Json &value);
  static Json encode(automation::Status value);
};

template <>
struct Codec<automation::Outcome> {
  static automation::Outcome decode(const Json &value);
  static Json encode(automation::Outcome value);
};

template <>
struct Codec<automation::Info> {
  static automation::Info decode(const Json &value);
  static Json encode(const automation::Info &value);
};

template <>
struct Codec<automation::ActionInput> {
  static automation::ActionInput decode(const Json &value);
  static Json encode(const automation::ActionInput &value);
};

template <>
struct Codec<automation::Request> {
  static automation::Request decode(const Json &value);
  static Json encode(const automation::Request &value);
};

template <>
struct Codec<automation::CreateInput> {
  static automation::CreateInput decode(const Json &value);
  static Json encode(const automation::CreateInput &value);
};

template <>
struct Codec<automation::Update> {
  static automation::Update decode(const Json &value);
  static Json encode(const automation::Update &value);
};

template <>
struct Codec<automation::UpdateInput> {
  static automation::UpdateInput decode(const Json &value);
  static Json encode(const automation::UpdateInput &value);
};

}  // namespace lazycode::schema
