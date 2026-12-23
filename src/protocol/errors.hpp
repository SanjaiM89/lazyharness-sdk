// Ported from upstream packages/protocol/src/errors.ts.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"
#include "schema/location.hpp"

namespace lazycode::protocol {

using Json = lazycode::schema::Json;

// Every API failure is one tagged error carrying its fields; the server
// answers with the status `httpStatus` reports for the tag.
struct LocationNotFoundError {
  lazycode::schema::location::PublicRef location;
  std::string message;

  bool operator==(const LocationNotFoundError &) const = default;
};
struct InvalidRequestError {
  std::string message;
  std::optional<std::string> kind;
  std::optional<std::string> field;

  bool operator==(const InvalidRequestError &) const = default;
};
struct RpcError {
  std::string type;
  std::string message;
  std::optional<Json> data;

  bool operator==(const RpcError &) const = default;
};
struct RpcInternalError {
  // One of: "rpc.internal", "rpc.invalid_output".
  std::string type;
  std::string message;
  std::optional<Json> data;

  bool operator==(const RpcInternalError &) const = default;
};
struct UnauthorizedError {
  std::string message;

  bool operator==(const UnauthorizedError &) const = default;
};
struct ConflictError {
  std::string message;
  std::optional<std::string> resource;

  bool operator==(const ConflictError &) const = default;
};
struct SessionBusyError {
  std::string sessionID;
  std::string message;

  bool operator==(const SessionBusyError &) const = default;
};
struct ServiceUnavailableError {
  std::string message;
  std::optional<std::string> service;

  bool operator==(const ServiceUnavailableError &) const = default;
};
struct UnknownError {
  std::string message;
  std::optional<std::string> ref;

  bool operator==(const UnknownError &) const = default;
};
struct ProviderNotFoundError {
  std::string providerID;
  std::string message;

  bool operator==(const ProviderNotFoundError &) const = default;
};
struct IntegrationNotFoundError {
  std::string integrationID;
  std::string message;

  bool operator==(const IntegrationNotFoundError &) const = default;
};
struct IntegrationAttemptNotFoundError {
  std::string integrationID;
  std::string attemptID;
  std::string message;

  bool operator==(const IntegrationAttemptNotFoundError &) const = default;
};
struct IntegrationMethodNotFoundError {
  std::string integrationID;
  std::string methodID;
  std::string message;

  bool operator==(const IntegrationMethodNotFoundError &) const = default;
};
struct ProjectNotFoundError {
  std::string projectID;
  std::string message;

  bool operator==(const ProjectNotFoundError &) const = default;
};
struct FileNotFoundError {
  std::string path;
  std::string message;

  bool operator==(const FileNotFoundError &) const = default;
};
struct PluginNotFoundError {
  std::string pluginID;
  std::string message;

  bool operator==(const PluginNotFoundError &) const = default;
};
struct AgentNotFoundError {
  std::string agentID;
  std::string message;

  bool operator==(const AgentNotFoundError &) const = default;
};
struct SessionNotFoundError {
  std::string sessionID;
  std::string message;

  bool operator==(const SessionNotFoundError &) const = default;
};
struct MessageNotFoundError {
  std::string sessionID;
  std::string messageID;
  std::string message;

  bool operator==(const MessageNotFoundError &) const = default;
};
struct SkillNotFoundError {
  std::string skill;
  std::string message;

  bool operator==(const SkillNotFoundError &) const = default;
};
struct SkillLoadError {
  std::string skill;
  std::string message;

  bool operator==(const SkillLoadError &) const = default;
};
struct McpServerNotFoundError {
  std::string server;
  std::string message;

  bool operator==(const McpServerNotFoundError &) const = default;
};
struct CommandNotFoundError {
  std::string command;
  std::string message;

  bool operator==(const CommandNotFoundError &) const = default;
};
struct CommandExecutionError {
  std::string command;
  std::string message;

  bool operator==(const CommandExecutionError &) const = default;
};
struct InvalidCursorError {
  std::string message;

  bool operator==(const InvalidCursorError &) const = default;
};
struct PermissionNotFoundError {
  std::string requestID;
  std::string message;

  bool operator==(const PermissionNotFoundError &) const = default;
};
struct PermissionSavedNotFoundError {
  std::string id;
  std::string message;

  bool operator==(const PermissionSavedNotFoundError &) const = default;
};
struct FormNotFoundError {
  std::string id;
  std::string message;

  bool operator==(const FormNotFoundError &) const = default;
};
struct FormAlreadySettledError {
  std::string id;
  std::string message;

  bool operator==(const FormAlreadySettledError &) const = default;
};
struct FormInvalidAnswerError {
  std::string id;
  std::string message;

  bool operator==(const FormInvalidAnswerError &) const = default;
};
struct ForbiddenError {
  std::string message;

  bool operator==(const ForbiddenError &) const = default;
};
struct PtyNotFoundError {
  std::string ptyID;
  std::string message;

  bool operator==(const PtyNotFoundError &) const = default;
};
struct PtyFeatureUnsupportedError {
  std::string feature;
  std::string message;

  bool operator==(const PtyFeatureUnsupportedError &) const = default;
};
struct ShellNotFoundError {
  std::string id;
  std::string message;

  bool operator==(const ShellNotFoundError &) const = default;
};
struct ModelNotFoundError {
  std::string providerID;
  std::string modelID;
  std::string message;

  bool operator==(const ModelNotFoundError &) const = default;
};
struct UnsupportedModelError {
  std::string providerID;
  std::string modelID;
  std::string capability;
  std::string message;

  bool operator==(const UnsupportedModelError &) const = default;
};
struct ProviderRequestError {
  std::string providerID;
  // One of: "authentication", "rate_limit", "content_filter", "invalid_request", "overloaded", "provider".
  std::string reason;
  std::string message;
  std::optional<int> status;
  std::optional<int> retryAfterMs;

  bool operator==(const ProviderRequestError &) const = default;
};
struct AutomationNotFoundError {
  std::string automationID;
  std::string message;

  bool operator==(const AutomationNotFoundError &) const = default;
};
struct VideoNotFoundError {
  std::string videoID;
  std::string message;

  bool operator==(const VideoNotFoundError &) const = default;
};
struct BlobNotFoundError {
  std::string blobID;
  std::string message;

  bool operator==(const BlobNotFoundError &) const = default;
};
struct ArtifactNotFoundError {
  std::string artifactID;
  std::string message;

  bool operator==(const ArtifactNotFoundError &) const = default;
};
struct MachineNotFoundError {
  std::string machine;
  std::string message;

  bool operator==(const MachineNotFoundError &) const = default;
};
struct PushDeviceNotFoundError {
  std::string deviceID;
  std::string message;

  bool operator==(const PushDeviceNotFoundError &) const = default;
};

using ApiErrorReason =
    std::variant<LocationNotFoundError,
                 InvalidRequestError,
                 RpcError,
                 RpcInternalError,
                 UnauthorizedError,
                 ConflictError,
                 SessionBusyError,
                 ServiceUnavailableError,
                 UnknownError,
                 ProviderNotFoundError,
                 IntegrationNotFoundError,
                 IntegrationAttemptNotFoundError,
                 IntegrationMethodNotFoundError,
                 ProjectNotFoundError,
                 FileNotFoundError,
                 PluginNotFoundError,
                 AgentNotFoundError,
                 SessionNotFoundError,
                 MessageNotFoundError,
                 SkillNotFoundError,
                 SkillLoadError,
                 McpServerNotFoundError,
                 CommandNotFoundError,
                 CommandExecutionError,
                 InvalidCursorError,
                 PermissionNotFoundError,
                 PermissionSavedNotFoundError,
                 FormNotFoundError,
                 FormAlreadySettledError,
                 FormInvalidAnswerError,
                 ForbiddenError,
                 PtyNotFoundError,
                 PtyFeatureUnsupportedError,
                 ShellNotFoundError,
                 ModelNotFoundError,
                 UnsupportedModelError,
                 ProviderRequestError,
                 AutomationNotFoundError,
                 VideoNotFoundError,
                 BlobNotFoundError,
                 ArtifactNotFoundError,
                 MachineNotFoundError,
                 PushDeviceNotFoundError>;

// The `_tag` name of the error on the wire.
std::string_view tag(const ApiErrorReason &reason);

// The HTTP status the server answers with for this error.
int httpStatus(const ApiErrorReason &reason);

// The HTTP status for an error tag, when it is a known one.
std::optional<int> httpStatusOf(std::string_view tag);

}  // namespace lazycode::protocol

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::ApiErrorReason> {
  static lazycode::protocol::ApiErrorReason decode(const Json &value);
  static Json encode(const lazycode::protocol::ApiErrorReason &value);
};

}  // namespace lazycode::schema
