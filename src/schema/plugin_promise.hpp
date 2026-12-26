#pragma once

#include <asio.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

#include "schema/plugin_contracts.hpp"
#include "schema/plugin_domains.hpp"
#include "schema/plugin_permission.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// Type-only declarations for packages/plugin/src/promise/*.ts (except the
// runtime plugin.ts and the adapter). Promise-returning callbacks map to asio
// awaitables of Result; AbortSignal maps to std::stop_token contexts.
namespace lazycode::schema::plugin_promise {

using namespace plugin_domains;

// The subset of client event payload types re-exported here.
using RpcEventPayload = Json;

template <class A = void, class E = Json>
using Promise = asio::awaitable<lazycode::Result<A, E>>;

struct PromiseContext {
  std::stop_token signal;
};

struct Registration {
  std::function<Promise<void>()> dispose;
};

struct ModelHookOptions {
  // Limits the hook to one provider; unscoped hooks apply to every provider.
  std::optional<std::string> providerID;
};

template <class Payload, class Failure = Json>
using NamedHooks = std::function<Promise<Registration>(
    const std::string &name, std::function<Promise<void, Failure>(Payload &)> callback)>;

template <class Payload, class Failure = Json>
using NamedModelHooks =
    std::function<Promise<Registration>(const std::string &name,
                                        std::function<Promise<void, Failure>(Payload &)> callback,
                                        const ModelHookOptions &options)>;

template <class Input>
using Transform =
    std::function<Promise<Registration>(std::function<void(Input &)> callback)>;

// --- agent.ts ---------------------------------------------------------------

struct AgentEditor {
  std::function<std::vector<agent::Info>()> list;
  std::function<std::optional<agent::Info>(const std::string &id)> get;
  std::function<void(std::optional<std::string> id)> default_;
  std::function<void(const std::string &id, std::function<void(agent::Info &)> update)> update;
  std::function<void(const std::string &id)> remove;
};

struct AgentDomain {
  Transform<AgentEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- aisdk.ts ---------------------------------------------------------------

using AISDKHookPayload = std::variant<AISDKSdkHook, AISDKLanguageHook>;

struct AISDKDomain {
  NamedModelHooks<AISDKHookPayload> hook;
};

// --- artifact.ts ------------------------------------------------------------

struct ArtifactProviderDefinition {
  std::string id;
  std::string name;
  std::vector<artifact::Capability> capabilities;
  std::vector<artifact::Visibility> audiences;
  artifact::Visibility defaultAudience = artifact::Visibility::local;
  std::string prompt;
  std::function<Promise<std::string>(const ArtifactTarget &target, const PromiseContext &context)>
      destination;
  std::function<Promise<ArtifactPublished>(const ArtifactPublishInput &input,
                                           const PromiseContext &context)>
      create;
  std::function<Promise<ArtifactPublished>(const artifact::ID &id,
                                           const ArtifactPublishInput &input,
                                           const PromiseContext &context)>
      update;
  std::function<Promise<std::map<std::string, std::vector<uint8_t>>>(
      const artifact::ID &id, const std::optional<Json> &receipt, const PromiseContext &context)>
      read;
  std::function<Promise<void>(const artifact::ID &id, const std::optional<Json> &receipt,
                              const PromiseContext &context)>
      delete_;
};

struct ArtifactEditor {
  std::function<void(const ArtifactProviderDefinition &definition)> add;
  std::function<void(const std::string &id)> remove;
  struct Default {
    std::function<std::optional<std::string>()> get;
    std::function<void(std::optional<std::string> providerID)> set;
  } default_;
};

struct ExperimentalArtifactDomain {
  Transform<ArtifactEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- command.ts -------------------------------------------------------------

struct CommandDefinition {
  std::string name;
  std::optional<std::string> description;
  std::function<Promise<void>(const CommandInvocation &input)> execute;
};

struct CommandEditor {
  std::function<void(const CommandDefinition &definition)> add;
};

struct CommandDomain {
  Transform<CommandEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- event.ts ---------------------------------------------------------------

struct SubscribeOptions {
  std::optional<std::vector<std::string>> types;
  std::stop_token signal;
  std::function<void()> onActivity;
};

using EventStream = util::Stream<Json, Json>;

struct EventDomain {
  std::function<EventStream(const std::optional<SubscribeOptions> &options)> subscribe;
};

// --- integration.ts ---------------------------------------------------------

struct IntegrationOAuthAuthorizationAuto {
  Promise<credential::OAuth> callback;
  std::optional<std::function<Promise<void>(const std::string &redirect)>> submit;
};

struct IntegrationOAuthAuthorizationCode {
  std::function<Promise<credential::OAuth>(const std::string &code)> callback;
};

struct IntegrationOAuthAuthorization {
  std::string url;
  std::string instructions;
  std::optional<std::string> notice;
  std::optional<double> expiresAt;
  std::variant<IntegrationOAuthAuthorizationAuto, IntegrationOAuthAuthorizationCode> mode;
};

struct IntegrationOAuthMethodRegistration {
  std::string integrationID;
  IntegrationOAuthMethod method;
  std::function<Promise<IntegrationOAuthAuthorization>(const form::Answer &answer)> authorize;
  std::function<Promise<credential::OAuth>(const credential::OAuth &credential)> refresh;
  std::function<Promise<void>(const credential::OAuth &credential)> revoke;
  std::function<std::optional<std::string>(const credential::OAuth &credential)> label;
};

struct IntegrationCommandMethodRegistration {
  std::string integrationID;
  IntegrationCommandMethod method;
};

struct IntegrationKeyMethodRegistration {
  std::string integrationID;
  IntegrationKeyMethod method;
};

struct IntegrationExternalMethodRegistration {
  std::string integrationID;
  IntegrationExternalMethod method;
};

struct IntegrationEnvMethodRegistration {
  std::string integrationID;
  IntegrationEnvMethod method;
};

using IntegrationMethodRegistration =
    std::variant<IntegrationOAuthMethodRegistration, IntegrationCommandMethodRegistration,
                 IntegrationKeyMethodRegistration, IntegrationExternalMethodRegistration,
                 IntegrationEnvMethodRegistration>;

struct IntegrationEditor {
  std::function<std::vector<IntegrationRef>()> list;
  std::function<std::optional<IntegrationRef>(const std::string &id)> get;
  std::function<void(const std::string &id,
                     std::function<void(IntegrationRef &)> update)>
      update;
  std::function<void(const std::string &id)> remove;
  struct MethodEditor {
    std::function<std::vector<IntegrationMethod>(const std::string &integrationID)> list;
    std::function<void(const IntegrationMethodRegistration &input)> update;
    std::function<void(const std::string &integrationID, const IntegrationMethod &method)> remove;
  } method;
};

struct IntegrationConnectionStatusInput {
  std::string integrationID;
  connection::Info connection;
  std::optional<connection::Status> status;
};

struct IntegrationDomain {
  Transform<IntegrationEditor> transform;
  std::function<Promise<void>()> reload;
  struct ConnectionMethods {
    std::function<Promise<std::optional<connection::Info>>(const std::string &integrationID)>
        active;
    std::function<Promise<std::optional<credential::Value>>(const connection::Info &connection)>
        resolve;
    std::function<Promise<void>(const IntegrationConnectionStatusInput &input)> status;
  } connection;
};

// --- mcp.ts -----------------------------------------------------------------

struct MCPEditor {
  std::function<std::vector<std::pair<std::string, mcp::ServerConfig>>()> list;
  std::function<std::optional<mcp::ServerConfig>(const std::string &name)> get;
  std::function<void(const std::string &name, const mcp::ServerConfig &config)> set;
  std::function<void(const std::string &name,
                     std::function<void(mcp::ServerConfig &)> update)>
      update;
  std::function<void(const std::string &name)> remove;
};

struct MCPDomain {
  Transform<MCPEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- model.ts ---------------------------------------------------------------

struct ModelEditor {
  std::function<std::vector<model::Info>(const std::optional<std::string> &providerID)> list;
  std::function<std::optional<model::Info>(const std::string &providerID,
                                           const std::string &modelID)>
      get;
  std::function<void(const std::string &providerID, const std::string &modelID,
                     std::function<void(model::Info &)> update)>
      update;
  std::function<void(const std::string &providerID, const std::string &modelID)> remove;
  struct DefaultSelection {
    std::function<std::optional<model::Ref>()> get;
    std::function<void(const std::string &providerID, const std::string &modelID)> set;
  } default_;
  struct ProviderView {
    std::function<std::vector<ProviderRecord>()> list;
    std::function<std::optional<ProviderRecord>(const std::string &providerID)> get;
  } provider;
};

struct ModelDomain {
  Transform<ModelEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- permission.ts ----------------------------------------------------------

using PermissionHookPayload = PermissionEvaluation;

struct PermissionDomain {
  NamedHooks<PermissionHookPayload> hook;
  // A deny or rejection with feedback rejects with Tool.Error.
  std::function<Promise<void, tool::Error>(const plugin_permission::AssertInput &input)> assert;
};

// --- provider.ts ------------------------------------------------------------

struct ProviderAddInput {
  provider::Info info;
  std::vector<model::Info> models;
  std::optional<connection::Info> sourceConnection;
};

struct ProviderEditor {
  std::function<std::vector<ProviderRecord>()> list;
  std::function<std::optional<ProviderRecord>(const std::string &providerID)> get;
  std::function<void(const ProviderAddInput &input)> add;
  std::function<void(const std::string &providerID,
                     std::function<void(provider::Info &)> update)>
      update;
  std::function<void(const std::string &providerID)> remove;
  struct ModelsEditor {
    std::function<void(const std::string &providerID, const std::vector<model::Info> &models)>
        set;
    std::function<void(const std::string &providerID, const std::string &modelID,
                       std::function<void(model::Info &)> update)>
        update;
    std::function<void(const std::string &providerID, const std::string &modelID)> remove;
  } models;
};

struct ProviderDomain {
  Transform<ProviderEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- push.ts ----------------------------------------------------------------

using PushHookPayload = PushSend;

struct ExperimentalPushDomain {
  NamedHooks<PushHookPayload> hook;
  std::function<Promise<void>(const PushNotification &notification)> send;
  std::function<Promise<void>(const std::vector<std::string> &ids)> clear;
};

// --- reference.ts -----------------------------------------------------------

struct ReferenceEditor {
  std::function<void(const std::string &name, const ReferenceSource &source)> add;
  std::function<void(const std::string &name)> remove;
  std::function<std::vector<std::pair<std::string, ReferenceSource>>()> list;
  std::function<std::optional<ReferenceSource>(const std::string &name)> get;
};

struct ReferenceDomain {
  Transform<ReferenceEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- rpc.ts -----------------------------------------------------------------

struct RpcCallContext {
  std::stop_token signal;
  RpcErrorFactory error;
};

using RpcHandler = std::function<Promise<Json>(const Json &input, const RpcCallContext &context)>;

struct RpcHandlers {
  std::map<std::string, RpcHandler> handlers;
};

struct RpcRegistration {
  Registration registration;
  struct Events {
    std::function<Promise<void>(const std::string &name, const Json &data)> emit;
  } events;
};

struct RpcDomain {
  std::function<Promise<RpcRegistration>(const rpc::Definition &definition,
                                         const RpcHandlers &handlers)>
      registerDefinition;
};

// --- session.ts -------------------------------------------------------------

using SessionHookPayload =
    std::variant<SessionFork, SessionPrompt, SessionContext, SessionCompaction, SessionGenerate,
                 SessionTitle, SessionModelResolve, SessionModelRequest, SessionHttpRequest,
                 SessionHttpResponse, SessionWebSocketHandshake, SessionWebSocketSend,
                 SessionWebSocketReceive, SessionRetry, SessionStep, SessionIdle>;

struct SessionDomain {
  NamedModelHooks<SessionHookPayload> hook;
};

// --- shell.ts ---------------------------------------------------------------

using ShellHookPayload = ShellCreateBefore;

struct ShellDomain {
  NamedHooks<ShellHookPayload> hook;
};

// --- skill.ts ---------------------------------------------------------------

struct SkillEditor {
  std::function<std::vector<skill::Info>()> list;
  std::function<std::optional<skill::Info>(const std::string &id)> get;
  std::function<void(const skill::Info &skill)> add;
  std::function<void(const std::string &id, std::function<void(skill::Info &)> update)> update;
  std::function<void(const std::string &id)> remove;
};

struct SkillDomain {
  Transform<SkillEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- storage.ts -------------------------------------------------------------

struct StorageDomain {
  std::function<Promise<std::optional<Json>>(const std::string &key)> get;
  std::function<Promise<void>(const std::string &key, const Json &value)> set;
  std::function<Promise<void>(const std::string &key)> remove;
  std::function<Promise<StorageScanResult>(const StorageScanOptions &options)> scan;
};

// --- tool.ts ----------------------------------------------------------------

struct ToolContext {
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  tool::CallID id;
  bool codemode = false;
  std::optional<tool::AutomationRef> automation;
  tool::Calls tool;
  // Aborts when the call is interrupted or the user stops the call.
  std::stop_token signal;
  std::function<Promise<void>(const tool::Metadata &update)> progress;
};

using ToolResult = tool::Result;
using ToolError = tool::Error;
using ToolOptions = tool::Options;
using ToolMetadata = tool::Metadata;

struct Info {
  std::string name;
  tool::ValueSchema input;
  std::optional<tool::Freeform> freeform;
  std::string description;
  std::function<Promise<ToolResult>(const Json &input, const ToolContext &context)> execute;
  std::optional<tool::ValueSchema> output;
  std::optional<ToolOptions> options;
};

struct IdentifiedTool {
  Info info;
  std::string id;
};

struct ToolExecuteBefore {
  std::string tool;
  std::optional<Info> info;
  bool codemode = false;
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  tool::CallID id;
  Json input;
};

struct ToolExecuteAfter {
  std::string tool;
  std::optional<Info> info;
  bool codemode = false;
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  tool::CallID id;
  Json input;
  enum class Status { completed, error } status = Status::completed;
  std::optional<ToolResult> result;
  std::optional<ToolError> error;
};

struct ToolHooks {
  ToolExecuteBefore executeBefore;
  ToolExecuteAfter executeAfter;
};

using ToolHookPayload = std::variant<ToolExecuteBefore, ToolExecuteAfter>;

struct ToolEditor {
  std::function<std::vector<IdentifiedTool>()> list;
  std::function<std::optional<IdentifiedTool>(const std::string &id)> get;
  std::function<void(const tool::Namespace &nameSpace)> nameSpace;
  std::function<void(const Info &tool)> add;
  std::function<void(const std::string &id, std::function<void(Info &)> update)> update;
  std::function<void(const std::string &id)> remove;
};

struct ToolDomain {
  Transform<ToolEditor> transform;
  std::function<Promise<void>()> reload;
  std::function<Promise<std::vector<IdentifiedTool>>()> list;
  NamedHooks<ToolHookPayload> hook;
};

// --- vcs.ts -----------------------------------------------------------------

struct VcsDiffInput : VcsScope {
  vcs::Mode mode = vcs::Mode::working;
  std::optional<std::string> base;
  int64_t context = 0;
  int64_t maxOutputBytes = 0;
};

struct VcsDefinition {
  std::string id;
  std::string name;
  std::function<Promise<void>(const VcsScope &input, const PromiseContext &context)> init;
  std::function<Promise<vcs::Info>(const VcsScope &input, const PromiseContext &context)> info;
  std::function<Promise<std::optional<vcs::Base>>(const VcsScope &input,
                                                  const PromiseContext &context)>
      base;
  std::function<Promise<vcs::BranchList>(const VcsBranchesInput &input,
                                         const PromiseContext &context)>
      branches;
  std::function<Promise<std::vector<vcs::FileStatus>>(const VcsScope &input,
                                                      const PromiseContext &context)>
      status;
  std::function<Promise<std::vector<file_diff::Info>>(const VcsDiffInput &input,
                                                      const PromiseContext &context)>
      diff;
};

struct VcsEditor {
  std::function<void(const VcsDefinition &definition)> add;
  struct Default {
    std::function<std::optional<std::string>()> get;
    std::function<void(const std::string &selection)> set;
  } default_;
};

struct VcsDomain {
  Transform<VcsEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- websearch.ts -----------------------------------------------------------

struct WebSearchDefinition {
  std::string id;
  std::string name;
  std::function<Promise<std::vector<websearch::Result>>(const websearch::ProviderInput &input,
                                                        const PromiseContext &context)>
      execute;
};

using WebSearchDefault = std::variant<std::string, bool>;

struct WebSearchEditor {
  std::function<void(const WebSearchDefinition &definition)> add;
  struct Default {
    std::function<std::optional<WebSearchDefault>()> get;
    std::function<void(const WebSearchDefault &selection)> set;
  } default_;
};

struct WebSearchDomain {
  Transform<WebSearchEditor> transform;
  std::function<Promise<void>()> reload;
};

// --- worktree.ts ------------------------------------------------------------

struct WorktreeDefinition {
  std::string id;
  std::function<Promise<WorktreeResult>(const WorktreeCreateInput &input,
                                        const PromiseContext &context)>
      create;
  std::function<Promise<void>(const WorktreeRemoveInput &input, const PromiseContext &context)>
      remove;
  std::function<Promise<std::vector<WorktreeEntry>>(const std::string &sourceDirectory,
                                                    const PromiseContext &context)>
      list;
};

struct WorktreeEditor {
  std::function<void(const WorktreeDefinition &definition)> add;
};

struct WorktreeDomain {
  Transform<WorktreeEditor> transform;
  std::function<Promise<void>()> reload;
};

}  // namespace lazycode::schema::plugin_promise
