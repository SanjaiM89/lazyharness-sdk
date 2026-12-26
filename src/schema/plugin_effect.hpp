#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/plugin_contracts.hpp"
#include "schema/plugin_domains.hpp"
#include "schema/plugin_permission.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// Type-only declarations for packages/plugin/src/effect/*.ts (except the
// runtime plugin.ts). Effect<A, E> maps to an asio awaitable of Result; the
// plugin runtime that supplies the domains remains unported.
namespace lazycode::schema::plugin_effect {

using namespace plugin_domains;

template <class A = void, class E = Json>
using Effect = asio::awaitable<lazycode::Result<A, E>>;

struct Registration {
  Effect<void> dispose;
};

struct ModelHookOptions {
  // Limits the hook to one provider; unscoped hooks apply to every provider.
  std::optional<std::string> providerID;
};

template <class Payload, class Failure = Json>
using NamedHooks = std::function<Effect<Registration>(
    const std::string &name, std::function<Effect<void, Failure>(Payload &)> callback)>;

template <class Payload, class Failure = Json>
using NamedModelHooks =
    std::function<Effect<Registration>(const std::string &name,
                                       std::function<Effect<void, Failure>(Payload &)> callback,
                                       const ModelHookOptions &options)>;

template <class Input>
using Transform =
    std::function<Effect<Registration>(std::function<void(Input &)> callback)>;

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
  std::function<Effect<void>()> reload;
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
  std::function<Effect<std::string>(const ArtifactTarget &target)> destination;
  std::function<Effect<ArtifactPublished>(const ArtifactPublishInput &input)> create;
  std::function<Effect<ArtifactPublished>(const artifact::ID &id,
                                          const ArtifactPublishInput &input)>
      update;
  std::function<Effect<std::map<std::string, std::vector<uint8_t>>>(
      const artifact::ID &id, const std::optional<Json> &receipt)>
      read;
  std::function<Effect<void>(const artifact::ID &id, const std::optional<Json> &receipt)> remove;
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
  std::function<Effect<void>()> reload;
};

// --- command.ts -------------------------------------------------------------

struct CommandDefinition {
  std::string name;
  std::optional<std::string> description;
  std::function<Effect<void>(const CommandInvocation &input)> execute;
};

struct CommandEditor {
  std::function<void(const CommandDefinition &definition)> add;
};

struct CommandDomain {
  Transform<CommandEditor> transform;
  std::function<Effect<void>()> reload;
};

// --- event.ts ---------------------------------------------------------------

struct EventSubscribeInput {
  std::optional<std::vector<std::string>> types;
};

using EventStream = util::Stream<Json, Json>;

struct EventDomain {
  std::function<EventStream(const std::optional<EventSubscribeInput> &input)> subscribe;
};

// --- integration.ts ---------------------------------------------------------

struct IntegrationOAuthAuthorizationAuto {
  Effect<credential::OAuth> callback;
  // Accepts a pasted redirect URL and settles callback with it.
  std::optional<std::function<Effect<void>(const std::string &redirect)>> submit;
};

struct IntegrationOAuthAuthorizationCode {
  std::function<Effect<credential::OAuth>(const std::string &code)> callback;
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
  std::function<Effect<IntegrationOAuthAuthorization>(const form::Answer &answer)> authorize;
  std::function<Effect<credential::OAuth>(const credential::OAuth &credential)> refresh;
  std::function<Effect<void>(const credential::OAuth &credential)> revoke;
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
  std::function<Effect<void>()> reload;
  struct ConnectionMethods {
    std::function<Effect<std::optional<connection::Info>>(const std::string &integrationID)>
        active;
    std::function<Effect<std::optional<credential::Value>>(const connection::Info &connection)>
        resolve;
    std::function<Effect<void>(const IntegrationConnectionStatusInput &input)> status;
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
  std::function<Effect<void>()> reload;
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
  std::function<Effect<void>()> reload;
};

// --- permission.ts ----------------------------------------------------------

using PermissionHookPayload = PermissionEvaluation;

struct PermissionDomain {
  NamedHooks<PermissionHookPayload> hook;
  // Fails with Tool.Error when denied or rejected with feedback.
  std::function<Effect<void, tool::Error>(const plugin_permission::AssertInput &input)> assert;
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
  std::function<Effect<void>()> reload;
};

// --- push.ts ----------------------------------------------------------------

using PushHookPayload = PushSend;

struct ExperimentalPushDomain {
  NamedHooks<PushHookPayload> hook;
  std::function<Effect<void>(const PushNotification &notification)> send;
  std::function<Effect<void>(const std::vector<std::string> &ids)> clear;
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
  std::function<Effect<void>()> reload;
};

// --- rpc.ts -----------------------------------------------------------------

using RpcHandler = std::function<Effect<Json, rpc::Failure>(const Json &input,
                                                            const RpcCallContext &context)>;

struct RpcHandlers {
  std::map<std::string, RpcHandler> handlers;
};

struct RpcRegistration {
  Registration registration;
  struct Events {
    std::function<Effect<void>(const std::string &name, const Json &data)> emit;
  } events;
};

struct RpcDomain {
  std::function<Effect<RpcRegistration>(const rpc::Definition &definition,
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
  std::function<Effect<void>()> reload;
};

// --- storage.ts -------------------------------------------------------------

struct StorageDomain {
  std::function<Effect<std::optional<Json>>(const std::string &key)> get;
  std::function<Effect<void>(const std::string &key, const Json &value)> set;
  std::function<Effect<void>(const std::string &key)> remove;
  std::function<Effect<StorageScanResult>(const StorageScanOptions &options)> scan;
};

// --- tool.ts ----------------------------------------------------------------

struct ToolExecuteBefore {
  std::string tool;
  std::optional<tool::Info> info;
  bool codemode = false;
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  tool::CallID id;
  Json input;
};

struct ToolExecuteAfter {
  std::string tool;
  std::optional<tool::Info> info;
  bool codemode = false;
  session_id::SessionID sessionID;
  agent::ID agent;
  session_message::ID messageID;
  tool::CallID id;
  Json input;
  enum class Status { completed, error } status = Status::completed;
  std::optional<tool::Result> result;
  std::optional<tool::Error> error;
};

using ToolHookPayload = std::variant<ToolExecuteBefore, ToolExecuteAfter>;

struct ToolEditor {
  std::function<std::vector<IdentifiedTool>()> list;
  std::function<std::optional<IdentifiedTool>(const std::string &id)> get;
  std::function<void(const tool::Namespace &nameSpace)> nameSpace;
  std::function<void(const tool::Info &tool)> add;
  std::function<void(const std::string &id, std::function<void(tool::Info &)> update)> update;
  std::function<void(const std::string &id)> remove;
};

struct ToolFailures {
  // execute.before may fail with Tool.Error; execute.after never fails.
  using ExecuteBefore = tool::Error;
  using ExecuteAfter = std::monostate;
};

struct ToolDomain {
  Transform<ToolEditor> transform;
  std::function<Effect<void>()> reload;
  std::function<Effect<std::vector<IdentifiedTool>>()> list;
  // Failure channel is Tool.Error for execute.before payloads.
  std::function<Effect<Registration>(
      const std::string &name, std::function<Effect<void, Json>(ToolHookPayload &)> callback)>
      hook;
};

// --- vcs.ts -----------------------------------------------------------------

struct VcsDiffInput : VcsScope {
  vcs::Mode mode = vcs::Mode::working;
  std::optional<std::string> base;
  int64_t context = 0;
  int64_t maxOutputBytes = 0;
  std::optional<vcs::Untracked> untracked;
};

struct VcsDefinition {
  std::string id;
  std::string name;
  std::function<Effect<void>(const VcsScope &input)> init;
  std::function<Effect<vcs::Info>(const VcsScope &input)> info;
  std::function<Effect<std::optional<vcs::Base>>(const VcsScope &input)> base;
  std::function<Effect<vcs::BranchList>(const VcsBranchesInput &input)> branches;
  std::function<Effect<std::vector<vcs::FileStatus>>(const VcsScope &input)> status;
  std::function<Effect<std::vector<file_diff::Info>>(const VcsDiffInput &input)> diff;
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
  std::function<Effect<void>()> reload;
};

// --- websearch.ts -----------------------------------------------------------

struct WebSearchDefinition {
  std::string id;
  std::string name;
  std::function<Effect<std::vector<websearch::Result>>(const websearch::ProviderInput &input)>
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
  std::function<Effect<void>()> reload;
};

// --- worktree.ts ------------------------------------------------------------

struct WorktreeDefinition {
  std::string id;
  std::function<Effect<WorktreeResult>(const WorktreeCreateInput &input)> create;
  std::function<Effect<void>(const WorktreeRemoveInput &input)> remove;
  std::function<Effect<std::vector<WorktreeEntry>>(const std::string &sourceDirectory)> list;
};

struct WorktreeEditor {
  std::function<void(const WorktreeDefinition &definition)> add;
};

struct WorktreeDomain {
  Transform<WorktreeEditor> transform;
  std::function<Effect<void>()> reload;
};

}  // namespace lazycode::schema::plugin_effect
