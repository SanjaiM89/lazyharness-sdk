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
#include "schema/credential.hpp"
#include "schema/llm.hpp"
#include "schema/location.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/prompt.hpp"
#include "schema/session_error.hpp"
#include "schema/shell.hpp"
#include "schema/skill.hpp"
#include "schema/snapshot.hpp"
#include "schema/token_usage.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::session_message {

// A "msg_" prefixed message identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();
// An event id with its leading evt_ replaced by msg_.
ID fromEvent(const std::string &eventID);

using Metadata = std::map<std::string, Json>;
using Native = std::map<std::string, Json>;

struct Base {
  ID id;
  std::optional<Metadata> metadata;
  struct Time {
    // Epoch milliseconds.
    double created = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Base &) const = default;
};

struct AgentSelected {
  Base base;
  agent::ID agent;
  std::optional<agent::ID> previous;

  bool operator==(const AgentSelected &) const = default;
};

struct ModelSelected {
  Base base;
  model::Ref model;
  std::optional<model::Ref> previous;

  bool operator==(const ModelSelected &) const = default;
};

struct SwitchedPlace {
  location::Ref location;
  std::optional<std::string> projectID;
  std::optional<std::string> subpath;

  bool operator==(const SwitchedPlace &) const = default;
};

struct LocationSwitched {
  Base base;
  location::Ref location;
  std::optional<std::string> projectID;
  std::optional<std::string> subpath;
  std::optional<SwitchedPlace> previous;

  bool operator==(const LocationSwitched &) const = default;
};

struct User {
  Base base;
  prompt::Prompt prompt;

  bool operator==(const User &) const = default;
};

// A User whose files may stay on the server.
struct MediaUser {
  Base base;
  std::string text;
  std::optional<std::vector<prompt::Attachment>> files;
  std::optional<std::vector<prompt::AgentAttachment>> agents;
  std::optional<std::vector<prompt::SkillAttachment>> skills;

  bool operator==(const MediaUser &) const = default;
};

struct Synthetic {
  Base base;
  std::string text;
  std::optional<std::string> description;

  bool operator==(const Synthetic &) const = default;
};

struct System {
  Base base;
  std::string text;
  std::optional<std::string> description;

  bool operator==(const System &) const = default;
};

struct Skill {
  Base base;
  skill::ID skill;
  skill::Name name;
  std::string text;

  bool operator==(const Skill &) const = default;
};

struct Shell {
  Base base;
  shell::ID shellID;
  std::string command;
  shell::Status status = shell::Status::running;
  std::optional<double> exit;
  std::optional<shell::Output> output;
  std::optional<double> completed;

  bool operator==(const Shell &) const = default;
};

struct ToolStateStreaming {
  std::string input;

  bool operator==(const ToolStateStreaming &) const = default;
};

struct ToolStateRunning {
  std::map<std::string, Json> input;
  std::map<std::string, Json> metadata;
  // A durable execute's data, saved when its start returned.
  std::optional<Json> data;

  bool operator==(const ToolStateRunning &) const = default;
};

struct ToolStateCompleted {
  std::map<std::string, Json> input;
  std::vector<tool::Content> content;  // non-empty
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const ToolStateCompleted &) const = default;
};

struct ToolStateError {
  std::map<std::string, Json> input;
  session_error::Error error;
  std::optional<std::vector<tool::Content>> content;  // non-empty when present
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const ToolStateError &) const = default;
};

using ToolState = std::variant<ToolStateStreaming, ToolStateRunning, ToolStateCompleted, ToolStateError>;

struct AssistantTool {
  std::string id;
  std::string name;
  std::optional<bool> executed;
  std::optional<Native> native;
  ToolState state;
  struct Time {
    double created = 0;
    std::optional<double> ran;
    std::optional<double> completed;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const AssistantTool &) const = default;
};

struct AssistantText {
  std::string text;
  std::optional<Native> native;

  bool operator==(const AssistantText &) const = default;
};

struct AssistantReasoning {
  std::string text;
  std::optional<Native> native;
  struct Time {
    double created = 0;
    std::optional<double> completed;

    bool operator==(const Time &) const = default;
  };
  std::optional<Time> time;

  bool operator==(const AssistantReasoning &) const = default;
};

using AssistantContent = std::variant<AssistantText, AssistantReasoning, AssistantTool>;

struct AssistantRetry {
  int64_t attempt = 0;
  double at = 0;
  session_error::Error error;

  bool operator==(const AssistantRetry &) const = default;
};

struct AssistantSnapshot {
  std::optional<snapshot::ID> start;
  std::optional<snapshot::ID> end;
  std::optional<std::vector<std::string>> files;

  bool operator==(const AssistantSnapshot &) const = default;
};

struct Assistant {
  Base base;
  agent::ID agent;
  model::Ref model;
  // The stored credential that served the step.
  std::optional<credential::ID> credentialID;
  std::vector<AssistantContent> content;
  std::optional<AssistantSnapshot> snapshot;
  std::optional<llm::FinishReason> finish;
  std::optional<std::string> rawFinish;
  std::optional<Native> native;
  std::optional<money::USD> cost;
  std::optional<token_usage::Info> tokens;
  std::optional<session_error::Error> error;
  std::optional<AssistantRetry> retry;
  struct Time {
    double created = 0;
    std::optional<double> firstToken;
    std::optional<double> streamed;
    std::optional<double> completed;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Assistant &) const = default;
};

enum class CompactionReason { auto_, manual };
std::string_view toString(CompactionReason value);

struct CompactionRunning {
  Base base;
  CompactionReason reason = CompactionReason::auto_;
  std::string summary;

  bool operator==(const CompactionRunning &) const = default;
};

struct CompactionCompleted {
  Base base;
  CompactionReason reason = CompactionReason::auto_;
  std::optional<model::Ref> model;
  std::optional<credential::ID> credentialID;
  std::optional<Native> native;
  std::string summary;
  std::optional<money::USD> cost;
  std::optional<token_usage::Info> tokens;

  bool operator==(const CompactionCompleted &) const = default;
};

struct CompactionFailed {
  Base base;
  CompactionReason reason = CompactionReason::auto_;
  session_error::Error error;
  std::optional<money::USD> cost;
  std::optional<token_usage::Info> tokens;

  bool operator==(const CompactionFailed &) const = default;
};

using Compaction = std::variant<CompactionRunning, CompactionCompleted, CompactionFailed>;

enum class IdleOutcome { succeeded, failed, interrupted };
std::string_view toString(IdleOutcome value);

struct Idle {
  Base base;
  IdleOutcome outcome = IdleOutcome::succeeded;
  std::optional<session_error::Error> error;

  bool operator==(const Idle &) const = default;
};

using Info = std::variant<AgentSelected, ModelSelected, LocationSwitched, User, Synthetic, System, Skill, Shell,
                          Assistant, Compaction, Idle>;

using MediaInfo = std::variant<AgentSelected, ModelSelected, LocationSwitched, MediaUser, Synthetic, System, Skill,
                               Shell, Assistant, Compaction, Idle>;

}  // namespace lazycode::schema::session_message

namespace lazycode::schema {

template <>
struct Codec<session_message::CompactionReason> {
  static session_message::CompactionReason decode(const Json &value);
  static Json encode(session_message::CompactionReason value);
};

template <>
struct Codec<session_message::ToolState> {
  static session_message::ToolState decode(const Json &value);
  static Json encode(const session_message::ToolState &value);
};

template <>
struct Codec<session_message::AssistantContent> {
  static session_message::AssistantContent decode(const Json &value);
  static Json encode(const session_message::AssistantContent &value);
};

template <>
struct Codec<session_message::Compaction> {
  static session_message::Compaction decode(const Json &value);
  static Json encode(const session_message::Compaction &value);
};

template <>
struct Codec<session_message::Info> {
  static session_message::Info decode(const Json &value);
  static Json encode(const session_message::Info &value);
};

template <>
struct Codec<session_message::MediaInfo> {
  static session_message::MediaInfo decode(const Json &value);
  static Json encode(const session_message::MediaInfo &value);
};

}  // namespace lazycode::schema
