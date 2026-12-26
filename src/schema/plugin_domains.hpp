#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "schema/agent.hpp"
#include "schema/artifact.hpp"
#include "schema/connection.hpp"
#include "schema/credential.hpp"
#include "schema/file_diff.hpp"
#include "schema/form.hpp"
#include "schema/integration.hpp"
#include "schema/location.hpp"
#include "schema/mcp.hpp"
#include "schema/model.hpp"
#include "schema/plugin_contracts.hpp"
#include "schema/plugin_permission.hpp"
#include "schema/prompt_input.hpp"
#include "schema/provider.hpp"
#include "schema/push.hpp"
#include "schema/rpc.hpp"
#include "schema/session.hpp"
#include "schema/session_error.hpp"
#include "schema/session_id.hpp"
#include "schema/session_inbox.hpp"
#include "schema/session_message.hpp"
#include "schema/skill.hpp"
#include "schema/token_usage.hpp"
#include "schema/tool.hpp"
#include "schema/tool_runtime.hpp"
#include "schema/vcs.hpp"
#include "schema/websearch.hpp"

// Payload and record contracts shared by the Effect and Promise plugin
// domain declarations in plugin_effect.hpp and plugin_promise.hpp.
namespace lazycode::schema::plugin_domains {

using plugin_contracts::StorageEntry;
using plugin_contracts::StorageScanOptions;
using plugin_contracts::StorageScanResult;
using plugin_contracts::WorktreeCreateInput;
using plugin_contracts::WorktreeEntry;
using plugin_contracts::WorktreeRemoveInput;
using plugin_contracts::WorktreeResult;

// --- integration ------------------------------------------------------------

struct IntegrationRef {
  std::string id;
  std::string name;

  bool operator==(const IntegrationRef &) const = default;
};

struct IntegrationOAuthMethod {
  std::string id;
  std::string label;
  std::optional<form::Fields> form;

  bool operator==(const IntegrationOAuthMethod &) const = default;
};

struct IntegrationCommandMethod {
  std::string id;
  std::string label;
  std::vector<std::string> command;

  bool operator==(const IntegrationCommandMethod &) const = default;
};

struct IntegrationKeyMethod {
  std::optional<std::string> label;
  std::optional<form::Fields> form;

  bool operator==(const IntegrationKeyMethod &) const = default;
};

struct IntegrationExternalMethod {
  std::string id;
  std::string label;
  std::optional<form::Fields> form;

  bool operator==(const IntegrationExternalMethod &) const = default;
};

struct IntegrationEnvMethod {
  std::vector<std::string> names;

  bool operator==(const IntegrationEnvMethod &) const = default;
};

using IntegrationMethod = std::variant<IntegrationOAuthMethod, IntegrationCommandMethod,
                                       IntegrationKeyMethod, IntegrationExternalMethod,
                                       IntegrationEnvMethod>;

// --- permission -------------------------------------------------------------

struct PermissionEvaluation {
  session_id::SessionID sessionID;
  std::optional<agent::ID> agent;
  std::string action;
  std::vector<std::string> resources;
  std::optional<std::map<std::string, Json>> metadata;
  std::optional<permission::Source> source;
  permission::Effect effect = permission::Effect::ask;
  std::optional<std::string> message;
};

// --- push -------------------------------------------------------------------

struct PushSend {
  std::string id;
  std::string type;  // turn | form | permission | plugin
  std::string sessionID;
  std::string directory;
  double time = 0;
  bool attention = false;
  push::Data data;
  std::string title;
  std::string body;
  bool skip = false;
};

struct PushNotification {
  std::string id;
  session_id::SessionID sessionID;
  std::optional<std::string> title;
  std::string body;
  std::optional<bool> attention;

  bool operator==(const PushNotification &) const = default;
};

// --- provider/model ---------------------------------------------------------

struct ProviderRecord {
  provider::Info provider;
  std::map<std::string, model::Info> models;
  std::optional<connection::Info> sourceConnection;
};

// --- reference --------------------------------------------------------------

struct ReferenceLocalSource {
  std::string type = "local";
  std::string path;

  bool operator==(const ReferenceLocalSource &) const = default;
};

struct ReferenceGitSource {
  std::string type = "git";
  std::string repository;
  std::optional<std::string> branch;

  bool operator==(const ReferenceGitSource &) const = default;
};

using ReferenceSource = std::variant<ReferenceLocalSource, ReferenceGitSource>;

// --- artifact ---------------------------------------------------------------

struct ArtifactFile {
  std::vector<uint8_t> bytes;
  std::string contentType;

  bool operator==(const ArtifactFile &) const = default;
};

struct ArtifactTarget {
  artifact::ID id;
  std::string title;
  std::optional<Json> receipt;

  bool operator==(const ArtifactTarget &) const = default;
};

struct ArtifactPublishInput {
  artifact::ID id;
  std::string title;
  // The entry file, relative to `assets`.
  std::string entry;
  artifact::Visibility visibility = artifact::Visibility::local;
  std::string destination;
  artifact::Manifest manifest;
  std::map<std::string, ArtifactFile> assets;
  // Server bundle and migration files by their path in the artifact.
  std::map<std::string, std::vector<uint8_t>> serverFiles;
  std::optional<Json> receipt;
  std::optional<session_id::SessionID> sessionID;
};

struct ArtifactPublished {
  std::optional<std::string> url;
  std::optional<Json> receipt;

  bool operator==(const ArtifactPublished &) const = default;
};

// --- command ----------------------------------------------------------------

struct CommandInvocation {
  session_id::SessionID sessionID;
  prompt_input::Prompt prompt;
  session_inbox::Delivery delivery = session_inbox::Delivery::steer;
};

// --- aisdk ------------------------------------------------------------------

struct AISDKSdkHook {
  model::Info model;
  std::string package;
  std::map<std::string, Json> options;
  std::optional<Json> sdk;
};

struct AISDKLanguageHook {
  model::Info model;
  Json sdk;
  std::map<std::string, Json> options;
  // LanguageModelV3; kept as an opaque JSON handle until AI SDK interop.
  std::optional<Json> language;
};

struct AISDKHooks {
  AISDKSdkHook sdk;
  AISDKLanguageHook language;
};

// --- shell ------------------------------------------------------------------

struct ShellCreateBefore {
  std::string command;
  std::string cwd;
  double timeout = 0;
  std::string shell;
  std::map<std::string, std::optional<std::string>> env;
};

// --- vcs --------------------------------------------------------------------

struct VcsScope {
  std::string directory;
  std::string worktree;
  std::string canonical;
  std::optional<std::string> store;

  bool operator==(const VcsScope &) const = default;
};

struct VcsBranchesInput : VcsScope {
  std::optional<std::string> search;
  std::optional<double> limit;

  bool operator==(const VcsBranchesInput &) const = default;
};

// --- session ----------------------------------------------------------------

struct SessionPrompt {
  session_id::SessionID sessionID;
  session_message::ID messageID;
  prompt_input::Prompt prompt;
  std::optional<std::map<std::string, Json>> metadata;
  session_inbox::Delivery delivery = session_inbox::Delivery::steer;
};

// Request overrides: typed generation keys plus any provider option.
struct SessionRequestOptions : ai::schema::GenerationOptionsFields {
  std::map<std::string, Json> extra;

  bool operator==(const SessionRequestOptions &) const = default;
};

// A request message: the AI message plus stored message metadata.
struct SessionRequestMessage {
  ai::schema::Message message;
  std::optional<std::map<std::string, Json>> metadata;
};

struct SessionRequest {
  session_id::SessionID sessionID;
  model::Ref model;
  std::vector<ai::schema::SystemPart> system;
  std::vector<SessionRequestMessage> messages;
  SessionRequestOptions options;
};

struct SessionToolDescription {
  std::string description;
  Json input;

  bool operator==(const SessionToolDescription &) const = default;
};

struct SessionContext : SessionRequest {
  agent::ID agent;
  std::map<std::string, SessionToolDescription> tools;
};

struct SessionCompactionResult {
  std::string summary;
  std::optional<session_message::Native> native;
  std::optional<std::map<std::string, Json>> metadata;
  std::optional<token_usage::Info> tokens;
};

struct SessionCompaction : SessionContext {
  // Set to use this compaction and skip the model request.
  std::optional<SessionCompactionResult> result;
};

struct SessionGenerate : SessionContext {};

struct SessionTitle : SessionRequest {
  // Set to use this title and skip the model request.
  std::optional<std::string> result;
};

enum class SessionRequestKind { primary, compaction, title, generate };

struct SessionModelResolve {
  session_id::SessionID sessionID;
  agent::ID agent;
  SessionRequestKind kind = SessionRequestKind::primary;
  model::Ref model;
};

struct SessionModelRequest {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  std::optional<std::string> baseURL;
  std::map<std::string, std::string> headers;
};

// Fetch Request/Response stand-ins: the runtime layer converts to/from the
// platform HTTP request types.
struct HttpRequest {
  std::string method;
  std::string url;
  std::map<std::string, std::string> headers;
  std::optional<std::string> body;
};

struct HttpResponse {
  int status = 0;
  std::map<std::string, std::string> headers;
  std::string body;
};

struct SessionHttpRequest {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  HttpRequest request;
  std::optional<HttpResponse> response;
};

struct SessionHttpResponse {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  HttpRequest request;
  HttpResponse response;
};

struct SessionWebSocketHandshake {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  std::string url;
  std::map<std::string, std::string> headers;
};

struct SessionWebSocketSend {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  std::string frame;
};

struct SessionWebSocketReceive {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  SessionRequestKind kind = SessionRequestKind::primary;
  std::string frame;
};

struct SessionRetryDecision {
  bool retry = false;
  // Set when retry is true.
  double delay = 0;

  bool operator==(const SessionRetryDecision &) const = default;
};

struct SessionRetry {
  session_id::SessionID sessionID;
  agent::ID agent;
  model::Ref model;
  session_error::Error error;
  double attempt = 0;
  SessionRetryDecision decision;
};

struct SessionIdleCodemode {
  session_id::SessionID sessionID;
  std::string jobID;

  bool operator==(const SessionIdleCodemode &) const = default;
};

struct SessionIdleShell {
  session_id::SessionID sessionID;
  std::string shellID;
  std::string command;

  bool operator==(const SessionIdleShell &) const = default;
};

struct SessionIdleSubagent {
  session_id::SessionID sessionID;
  session_id::SessionID childSessionID;
  std::string agent;
  std::string description;

  bool operator==(const SessionIdleSubagent &) const = default;
};

struct SessionIdleImage {
  session_id::SessionID sessionID;
  std::string path;
  std::string model;

  bool operator==(const SessionIdleImage &) const = default;
};

struct SessionIdleVideo {
  session_id::SessionID sessionID;
  std::string path;

  bool operator==(const SessionIdleVideo &) const = default;
};

using SessionIdleBackground = std::variant<SessionIdleCodemode, SessionIdleShell, SessionIdleSubagent,
                                            SessionIdleImage, SessionIdleVideo>;

struct SessionIdle {
  session_id::SessionID sessionID;
  std::vector<SessionIdleBackground> background;
};

struct SessionStepMessage {
  std::string text;
  std::optional<std::string> description;
  std::optional<std::map<std::string, Json>> metadata;

  bool operator==(const SessionStepMessage &) const = default;
};

struct SessionStep {
  session_id::SessionID sessionID;
  bool first = false;
  std::vector<SessionStepMessage> messages;
};

struct SessionFork {
  session_id::SessionID sessionID;

  bool operator==(const SessionFork &) const = default;
};

struct SessionHooks {
  SessionFork fork;
  SessionPrompt prompt;
  SessionContext context;
  SessionCompaction compaction;
  SessionGenerate generate;
  SessionTitle title;
  SessionModelResolve modelResolve;
  SessionModelRequest modelRequest;
  SessionHttpRequest httpRequest;
  SessionHttpResponse httpResponse;
  SessionWebSocketHandshake wsHandshake;
  SessionWebSocketSend wsSend;
  SessionWebSocketReceive wsReceive;
  SessionRetry retry;
  SessionStep step;
  SessionIdle idle;
};

// --- tool -------------------------------------------------------------------

// `Tool.Info & { readonly id: string }`.
struct IdentifiedTool {
  tool::Info info;
  std::string id;
};

struct IdentifiedPromiseTool;  // defined in plugin_promise.hpp

// --- rpc --------------------------------------------------------------------

// Rpc.ErrorFactory<M> erased over the method's concrete error map.
using RpcErrorFactory =
    std::function<rpc::Failure(const std::string &type, const std::string &message, const Json &data)>;

struct RpcCallContext {
  RpcErrorFactory error;
};

}  // namespace lazycode::schema::plugin_domains
