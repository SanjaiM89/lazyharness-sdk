#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/file_diff.hpp"
#include "schema/v1/permission.hpp"

namespace lazycode::schema::session_v1 {

// A "msg" prefixed legacy message identifier.
using MessageID = std::string;
bool isValidMessageID(std::string_view value);
// The given id, otherwise "msg_" plus an ascending identifier.
MessageID ascendingMessageID(std::optional<MessageID> id = std::nullopt);

// A "prt" prefixed legacy part identifier.
using PartID = std::string;
bool isValidPartID(std::string_view value);
// The given id, otherwise "prt_" plus an ascending identifier.
PartID ascendingPartID(std::optional<PartID> id = std::nullopt);

struct OutputLengthError {
  bool operator==(const OutputLengthError &) const = default;
};

struct AuthError {
  std::string providerID;
  std::string message;

  bool operator==(const AuthError &) const = default;
};

struct AbortedError {
  std::string message;

  bool operator==(const AbortedError &) const = default;
};

struct StructuredOutputError {
  std::string message;
  int64_t retries = 0;

  bool operator==(const StructuredOutputError &) const = default;
};

struct APIError {
  std::string message;
  std::optional<int64_t> statusCode;
  bool isRetryable = false;
  std::optional<std::map<std::string, std::string>> responseHeaders;
  std::optional<std::string> responseBody;
  std::optional<std::map<std::string, std::string>> metadata;

  bool operator==(const APIError &) const = default;
};

struct ContextOverflowError {
  std::string message;
  std::optional<std::string> responseBody;

  bool operator==(const ContextOverflowError &) const = default;
};

struct ContentFilterError {
  std::string message;

  bool operator==(const ContentFilterError &) const = default;
};

struct UnknownError {
  std::string message;
  std::optional<std::string> ref;

  bool operator==(const UnknownError &) const = default;
};

using AssistantError = std::variant<AuthError, UnknownError, OutputLengthError, AbortedError, StructuredOutputError,
                                    ContextOverflowError, ContentFilterError, APIError>;

struct TextFormat {
  bool operator==(const TextFormat &) const = default;
};

struct JsonSchemaFormat {
  std::map<std::string, Json> schema;
  int64_t retryCount = 2;

  bool operator==(const JsonSchemaFormat &) const = default;
};

using OutputFormat = std::variant<TextFormat, JsonSchemaFormat>;

struct PartBase {
  PartID id;
  std::string sessionID;
  MessageID messageID;

  bool operator==(const PartBase &) const = default;
};

struct MessageBase {
  MessageID id;
  std::string sessionID;

  bool operator==(const MessageBase &) const = default;
};

struct PartTime {
  int64_t start = 0;
  std::optional<int64_t> end;

  bool operator==(const PartTime &) const = default;
};

struct RangePoint {
  int64_t line = 0;
  int64_t character = 0;

  bool operator==(const RangePoint &) const = default;
};

struct Range {
  RangePoint start;
  RangePoint end;

  bool operator==(const Range &) const = default;
};

struct FileSourceText {
  std::string value;
  double start = 0;
  double end = 0;

  bool operator==(const FileSourceText &) const = default;
};

struct FileSource {
  FileSourceText text;
  std::string path;

  bool operator==(const FileSource &) const = default;
};

struct SymbolSource {
  FileSourceText text;
  std::string path;
  Range range;
  std::string name;
  int64_t kind = 0;

  bool operator==(const SymbolSource &) const = default;
};

struct ResourceSource {
  FileSourceText text;
  std::string clientName;
  std::string uri;

  bool operator==(const ResourceSource &) const = default;
};

using FilePartSource = std::variant<FileSource, SymbolSource, ResourceSource>;

struct SnapshotPart {
  PartBase base;
  std::string snapshot;

  bool operator==(const SnapshotPart &) const = default;
};

struct PatchPart {
  PartBase base;
  std::string hash;
  std::vector<std::string> files;

  bool operator==(const PatchPart &) const = default;
};

struct TextPart {
  PartBase base;
  std::string text;
  std::optional<bool> synthetic;
  std::optional<bool> ignored;
  std::optional<PartTime> time;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const TextPart &) const = default;
};

struct ReasoningPart {
  PartBase base;
  std::string text;
  std::optional<std::map<std::string, Json>> metadata;
  PartTime time;

  bool operator==(const ReasoningPart &) const = default;
};

struct FilePart {
  PartBase base;
  std::string mime;
  std::optional<std::string> filename;
  std::string url;
  std::optional<FilePartSource> source;

  bool operator==(const FilePart &) const = default;
};

struct SourceRef {
  std::string value;
  int64_t start = 0;
  int64_t end = 0;

  bool operator==(const SourceRef &) const = default;
};

struct AgentPart {
  PartBase base;
  std::string name;
  std::optional<SourceRef> source;

  bool operator==(const AgentPart &) const = default;
};

struct CompactionPart {
  PartBase base;
  bool auto_ = false;
  std::optional<bool> overflow;
  std::optional<MessageID> tail_start_id;

  bool operator==(const CompactionPart &) const = default;
};

struct SubtaskModel {
  std::string providerID;
  std::string modelID;

  bool operator==(const SubtaskModel &) const = default;
};

struct SubtaskPart {
  PartBase base;
  std::string prompt;
  std::string description;
  std::string agent;
  std::optional<SubtaskModel> model;
  std::optional<std::string> command;

  bool operator==(const SubtaskPart &) const = default;
};

struct RetryPart {
  PartBase base;
  int64_t attempt = 0;
  APIError error;
  struct Time {
    int64_t created = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const RetryPart &) const = default;
};

struct StepStartPart {
  PartBase base;
  std::optional<std::string> snapshot;

  bool operator==(const StepStartPart &) const = default;
};

struct Tokens {
  std::optional<double> total;
  double input = 0;
  double output = 0;
  double reasoning = 0;
  struct Cache {
    double read = 0;
    double write = 0;

    bool operator==(const Cache &) const = default;
  } cache;

  bool operator==(const Tokens &) const = default;
};

struct StepFinishPart {
  PartBase base;
  std::string reason;
  std::optional<std::string> snapshot;
  double cost = 0;
  Tokens tokens;

  bool operator==(const StepFinishPart &) const = default;
};

struct ToolStatePending {
  std::map<std::string, Json> input;
  std::string raw;

  bool operator==(const ToolStatePending &) const = default;
};

struct ToolStateRunning {
  std::map<std::string, Json> input;
  std::optional<std::string> title;
  std::optional<std::map<std::string, Json>> metadata;
  struct Time {
    int64_t start = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const ToolStateRunning &) const = default;
};

struct ToolStateCompleted {
  std::map<std::string, Json> input;
  std::string output;
  std::string title;
  std::map<std::string, Json> metadata;
  struct Time {
    int64_t start = 0;
    int64_t end = 0;
    std::optional<int64_t> compacted;

    bool operator==(const Time &) const = default;
  } time;
  std::optional<std::vector<FilePart>> attachments;

  bool operator==(const ToolStateCompleted &) const = default;
};

struct ToolStateError {
  std::map<std::string, Json> input;
  std::string error;
  std::optional<std::map<std::string, Json>> metadata;
  struct Time {
    int64_t start = 0;
    int64_t end = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const ToolStateError &) const = default;
};

using ToolState = std::variant<ToolStatePending, ToolStateRunning, ToolStateCompleted, ToolStateError>;

struct ToolPart {
  PartBase base;
  std::string callID;
  std::string tool;
  ToolState state;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const ToolPart &) const = default;
};

using Part = std::variant<TextPart, SubtaskPart, ReasoningPart, FilePart, ToolPart, StepStartPart, StepFinishPart,
                          SnapshotPart, PatchPart, AgentPart, RetryPart, CompactionPart>;

struct TextPartInput {
  std::optional<PartID> id;
  std::string text;
  std::optional<bool> synthetic;
  std::optional<bool> ignored;
  std::optional<PartTime> time;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const TextPartInput &) const = default;
};

struct FilePartInput {
  std::optional<PartID> id;
  std::string mime;
  std::optional<std::string> filename;
  std::string url;
  std::optional<FilePartSource> source;

  bool operator==(const FilePartInput &) const = default;
};

struct AgentPartInput {
  std::optional<PartID> id;
  std::string name;
  std::optional<SourceRef> source;

  bool operator==(const AgentPartInput &) const = default;
};

struct SubtaskPartInput {
  std::optional<PartID> id;
  std::string prompt;
  std::string description;
  std::string agent;
  std::optional<SubtaskModel> model;
  std::optional<std::string> command;

  bool operator==(const SubtaskPartInput &) const = default;
};

struct UserSummary {
  std::optional<std::string> title;
  std::optional<std::string> body;
  std::vector<file_diff::LegacyInfo> diffs;

  bool operator==(const UserSummary &) const = default;
};

struct UserModel {
  std::string providerID;
  std::string modelID;
  std::optional<std::string> variant;

  bool operator==(const UserModel &) const = default;
};

struct User {
  MessageBase base;
  struct Time {
    double created = 0;

    bool operator==(const Time &) const = default;
  } time;
  std::optional<OutputFormat> format;
  std::optional<UserSummary> summary;
  std::string agent;
  UserModel model;
  std::optional<std::string> system;
  std::optional<std::map<std::string, bool>> tools;

  bool operator==(const User &) const = default;
};

struct Assistant {
  MessageBase base;
  struct Time {
    int64_t created = 0;
    std::optional<int64_t> completed;

    bool operator==(const Time &) const = default;
  } time;
  std::optional<AssistantError> error;
  MessageID parentID;
  std::string modelID;
  std::string providerID;
  std::string mode;
  std::string agent;
  struct Path {
    std::string cwd;
    std::string root;

    bool operator==(const Path &) const = default;
  } path;
  std::optional<bool> summary;
  double cost = 0;
  Tokens tokens;
  std::optional<Json> structured;
  std::optional<std::string> variant;
  std::optional<std::string> finish;

  bool operator==(const Assistant &) const = default;
};

using Info = std::variant<User, Assistant>;

struct SessionSummary {
  double additions = 0;
  double deletions = 0;
  double files = 0;
  std::optional<std::vector<file_diff::LegacyInfo>> diffs;

  bool operator==(const SessionSummary &) const = default;
};

struct SessionTokens {
  double input = 0;
  double output = 0;
  double reasoning = 0;
  struct Cache {
    double read = 0;
    double write = 0;

    bool operator==(const Cache &) const = default;
  } cache;

  bool operator==(const SessionTokens &) const = default;
};

struct SessionShare {
  std::string url;

  bool operator==(const SessionShare &) const = default;
};

struct SessionRevert {
  MessageID messageID;
  std::optional<PartID> partID;
  std::optional<std::string> snapshot;
  std::optional<std::string> diff;

  bool operator==(const SessionRevert &) const = default;
};

struct SessionModel {
  std::string id;
  std::string providerID;
  std::optional<std::string> variant;

  bool operator==(const SessionModel &) const = default;
};

struct SessionInfo {
  std::string id;
  std::string slug;
  std::string projectID;
  std::optional<std::string> workspaceID;
  std::string directory;
  std::optional<std::string> path;
  std::optional<std::string> parentID;
  std::optional<SessionSummary> summary;
  std::optional<double> cost;
  std::optional<SessionTokens> tokens;
  std::optional<SessionShare> share;
  std::optional<std::string> title;
  std::optional<std::string> agent;
  std::optional<SessionModel> model;
  std::string version;
  std::optional<std::map<std::string, Json>> metadata;
  struct Time {
    int64_t created = 0;
    int64_t updated = 0;
    std::optional<int64_t> compacting;
    std::optional<double> archived;

    bool operator==(const Time &) const = default;
  } time;
  std::optional<permission_v1::Ruleset> permission;
  std::optional<SessionRevert> revert;

  bool operator==(const SessionInfo &) const = default;
};

const event::Definition &Created();
const event::Definition &Updated();
const event::Definition &Deleted();
const event::Definition &MessageUpdated();
const event::Definition &MessageRemoved();
const event::Definition &PartUpdated();
const event::Definition &PartRemoved();
const event::Definition &PartDelta();
const event::Definition &Diff();
const event::Definition &Error();

namespace events {

using ::lazycode::schema::session_v1::Created;
using ::lazycode::schema::session_v1::Deleted;
using ::lazycode::schema::session_v1::Diff;
using ::lazycode::schema::session_v1::Error;
using ::lazycode::schema::session_v1::MessageRemoved;
using ::lazycode::schema::session_v1::MessageUpdated;
using ::lazycode::schema::session_v1::PartDelta;
using ::lazycode::schema::session_v1::PartRemoved;
using ::lazycode::schema::session_v1::PartUpdated;
using ::lazycode::schema::session_v1::Updated;

const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::session_v1

namespace lazycode::schema {

template <>
struct Codec<session_v1::OutputLengthError> {
  static session_v1::OutputLengthError decode(const Json &value);
  static Json encode(const session_v1::OutputLengthError &value);
};

template <>
struct Codec<session_v1::AuthError> {
  static session_v1::AuthError decode(const Json &value);
  static Json encode(const session_v1::AuthError &value);
};

template <>
struct Codec<session_v1::AbortedError> {
  static session_v1::AbortedError decode(const Json &value);
  static Json encode(const session_v1::AbortedError &value);
};

template <>
struct Codec<session_v1::StructuredOutputError> {
  static session_v1::StructuredOutputError decode(const Json &value);
  static Json encode(const session_v1::StructuredOutputError &value);
};

template <>
struct Codec<session_v1::APIError> {
  static session_v1::APIError decode(const Json &value);
  static Json encode(const session_v1::APIError &value);
};

template <>
struct Codec<session_v1::ContextOverflowError> {
  static session_v1::ContextOverflowError decode(const Json &value);
  static Json encode(const session_v1::ContextOverflowError &value);
};

template <>
struct Codec<session_v1::ContentFilterError> {
  static session_v1::ContentFilterError decode(const Json &value);
  static Json encode(const session_v1::ContentFilterError &value);
};

template <>
struct Codec<session_v1::UnknownError> {
  static session_v1::UnknownError decode(const Json &value);
  static Json encode(const session_v1::UnknownError &value);
};

template <>
struct Codec<session_v1::AssistantError> {
  static session_v1::AssistantError decode(const Json &value);
  static Json encode(const session_v1::AssistantError &value);
};

template <>
struct Codec<session_v1::OutputFormat> {
  static session_v1::OutputFormat decode(const Json &value);
  static Json encode(const session_v1::OutputFormat &value);
};

template <>
struct Codec<session_v1::PartTime> {
  static session_v1::PartTime decode(const Json &value);
  static Json encode(const session_v1::PartTime &value);
};

template <>
struct Codec<session_v1::RangePoint> {
  static session_v1::RangePoint decode(const Json &value);
  static Json encode(const session_v1::RangePoint &value);
};

template <>
struct Codec<session_v1::Range> {
  static session_v1::Range decode(const Json &value);
  static Json encode(const session_v1::Range &value);
};

template <>
struct Codec<session_v1::FileSourceText> {
  static session_v1::FileSourceText decode(const Json &value);
  static Json encode(const session_v1::FileSourceText &value);
};

template <>
struct Codec<session_v1::FilePartSource> {
  static session_v1::FilePartSource decode(const Json &value);
  static Json encode(const session_v1::FilePartSource &value);
};

template <>
struct Codec<session_v1::SourceRef> {
  static session_v1::SourceRef decode(const Json &value);
  static Json encode(const session_v1::SourceRef &value);
};

template <>
struct Codec<session_v1::SubtaskModel> {
  static session_v1::SubtaskModel decode(const Json &value);
  static Json encode(const session_v1::SubtaskModel &value);
};

template <>
struct Codec<session_v1::Tokens> {
  static session_v1::Tokens decode(const Json &value);
  static Json encode(const session_v1::Tokens &value);
};

template <>
struct Codec<session_v1::ToolState> {
  static session_v1::ToolState decode(const Json &value);
  static Json encode(const session_v1::ToolState &value);
};

template <>
struct Codec<session_v1::Part> {
  static session_v1::Part decode(const Json &value);
  static Json encode(const session_v1::Part &value);
};

template <>
struct Codec<session_v1::TextPartInput> {
  static session_v1::TextPartInput decode(const Json &value);
  static Json encode(const session_v1::TextPartInput &value);
};

template <>
struct Codec<session_v1::FilePartInput> {
  static session_v1::FilePartInput decode(const Json &value);
  static Json encode(const session_v1::FilePartInput &value);
};

template <>
struct Codec<session_v1::AgentPartInput> {
  static session_v1::AgentPartInput decode(const Json &value);
  static Json encode(const session_v1::AgentPartInput &value);
};

template <>
struct Codec<session_v1::SubtaskPartInput> {
  static session_v1::SubtaskPartInput decode(const Json &value);
  static Json encode(const session_v1::SubtaskPartInput &value);
};

template <>
struct Codec<session_v1::Info> {
  static session_v1::Info decode(const Json &value);
  static Json encode(const session_v1::Info &value);
};

template <>
struct Codec<session_v1::SessionInfo> {
  static session_v1::SessionInfo decode(const Json &value);
  static Json encode(const session_v1::SessionInfo &value);
};

}  // namespace lazycode::schema
