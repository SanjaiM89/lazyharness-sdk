#include "protocol/errors.hpp"

#include <type_traits>
#include <utility>

namespace lazycode::protocol {

std::string_view tag(const ApiErrorReason &reason) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, LocationNotFoundError>) return "LocationNotFoundError";
        else if constexpr (std::is_same_v<T, InvalidRequestError>) return "InvalidRequestError";
        else if constexpr (std::is_same_v<T, RpcError>) return "RpcError";
        else if constexpr (std::is_same_v<T, RpcInternalError>) return "RpcInternalError";
        else if constexpr (std::is_same_v<T, UnauthorizedError>) return "UnauthorizedError";
        else if constexpr (std::is_same_v<T, ConflictError>) return "ConflictError";
        else if constexpr (std::is_same_v<T, SessionBusyError>) return "SessionBusyError";
        else if constexpr (std::is_same_v<T, ServiceUnavailableError>) return "ServiceUnavailableError";
        else if constexpr (std::is_same_v<T, UnknownError>) return "UnknownError";
        else if constexpr (std::is_same_v<T, ProviderNotFoundError>) return "ProviderNotFoundError";
        else if constexpr (std::is_same_v<T, IntegrationNotFoundError>) return "IntegrationNotFoundError";
        else if constexpr (std::is_same_v<T, IntegrationAttemptNotFoundError>) return "IntegrationAttemptNotFoundError";
        else if constexpr (std::is_same_v<T, IntegrationMethodNotFoundError>) return "IntegrationMethodNotFoundError";
        else if constexpr (std::is_same_v<T, ProjectNotFoundError>) return "ProjectNotFoundError";
        else if constexpr (std::is_same_v<T, FileNotFoundError>) return "FileNotFoundError";
        else if constexpr (std::is_same_v<T, PluginNotFoundError>) return "PluginNotFoundError";
        else if constexpr (std::is_same_v<T, AgentNotFoundError>) return "AgentNotFoundError";
        else if constexpr (std::is_same_v<T, SessionNotFoundError>) return "SessionNotFoundError";
        else if constexpr (std::is_same_v<T, MessageNotFoundError>) return "MessageNotFoundError";
        else if constexpr (std::is_same_v<T, SkillNotFoundError>) return "SkillNotFoundError";
        else if constexpr (std::is_same_v<T, SkillLoadError>) return "SkillLoadError";
        else if constexpr (std::is_same_v<T, McpServerNotFoundError>) return "McpServerNotFoundError";
        else if constexpr (std::is_same_v<T, CommandNotFoundError>) return "CommandNotFoundError";
        else if constexpr (std::is_same_v<T, CommandExecutionError>) return "CommandExecutionError";
        else if constexpr (std::is_same_v<T, InvalidCursorError>) return "InvalidCursorError";
        else if constexpr (std::is_same_v<T, PermissionNotFoundError>) return "PermissionNotFoundError";
        else if constexpr (std::is_same_v<T, PermissionSavedNotFoundError>) return "PermissionSavedNotFoundError";
        else if constexpr (std::is_same_v<T, FormNotFoundError>) return "FormNotFoundError";
        else if constexpr (std::is_same_v<T, FormAlreadySettledError>) return "FormAlreadySettledError";
        else if constexpr (std::is_same_v<T, FormInvalidAnswerError>) return "FormInvalidAnswerError";
        else if constexpr (std::is_same_v<T, ForbiddenError>) return "ForbiddenError";
        else if constexpr (std::is_same_v<T, PtyNotFoundError>) return "PtyNotFoundError";
        else if constexpr (std::is_same_v<T, PtyFeatureUnsupportedError>) return "PtyFeatureUnsupportedError";
        else if constexpr (std::is_same_v<T, ShellNotFoundError>) return "ShellNotFoundError";
        else if constexpr (std::is_same_v<T, ModelNotFoundError>) return "ModelNotFoundError";
        else if constexpr (std::is_same_v<T, UnsupportedModelError>) return "UnsupportedModelError";
        else if constexpr (std::is_same_v<T, ProviderRequestError>) return "ProviderRequestError";
        else if constexpr (std::is_same_v<T, AutomationNotFoundError>) return "AutomationNotFoundError";
        else if constexpr (std::is_same_v<T, VideoNotFoundError>) return "VideoNotFoundError";
        else if constexpr (std::is_same_v<T, BlobNotFoundError>) return "BlobNotFoundError";
        else if constexpr (std::is_same_v<T, ArtifactNotFoundError>) return "ArtifactNotFoundError";
        else if constexpr (std::is_same_v<T, MachineNotFoundError>) return "MachineNotFoundError";
        else if constexpr (std::is_same_v<T, PushDeviceNotFoundError>) return "PushDeviceNotFoundError";
      },
      reason);
}

int httpStatus(const ApiErrorReason &reason) {
  return std::visit(
      [](const auto &item) -> int {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, LocationNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, InvalidRequestError>) return 400;
        else if constexpr (std::is_same_v<T, RpcError>) return 400;
        else if constexpr (std::is_same_v<T, RpcInternalError>) return 500;
        else if constexpr (std::is_same_v<T, UnauthorizedError>) return 401;
        else if constexpr (std::is_same_v<T, ConflictError>) return 409;
        else if constexpr (std::is_same_v<T, SessionBusyError>) return 409;
        else if constexpr (std::is_same_v<T, ServiceUnavailableError>) return 503;
        else if constexpr (std::is_same_v<T, UnknownError>) return 500;
        else if constexpr (std::is_same_v<T, ProviderNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, IntegrationNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, IntegrationAttemptNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, IntegrationMethodNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, ProjectNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, FileNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, PluginNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, AgentNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, SessionNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, MessageNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, SkillNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, SkillLoadError>) return 502;
        else if constexpr (std::is_same_v<T, McpServerNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, CommandNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, CommandExecutionError>) return 500;
        else if constexpr (std::is_same_v<T, InvalidCursorError>) return 400;
        else if constexpr (std::is_same_v<T, PermissionNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, PermissionSavedNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, FormNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, FormAlreadySettledError>) return 409;
        else if constexpr (std::is_same_v<T, FormInvalidAnswerError>) return 400;
        else if constexpr (std::is_same_v<T, ForbiddenError>) return 403;
        else if constexpr (std::is_same_v<T, PtyNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, PtyFeatureUnsupportedError>) return 501;
        else if constexpr (std::is_same_v<T, ShellNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, ModelNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, UnsupportedModelError>) return 422;
        else if constexpr (std::is_same_v<T, ProviderRequestError>) return 502;
        else if constexpr (std::is_same_v<T, AutomationNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, VideoNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, BlobNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, ArtifactNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, MachineNotFoundError>) return 404;
        else if constexpr (std::is_same_v<T, PushDeviceNotFoundError>) return 404;
      },
      reason);
}

std::optional<int> httpStatusOf(std::string_view tag) {
  if (tag == "LocationNotFoundError") return 404;
  if (tag == "InvalidRequestError") return 400;
  if (tag == "RpcError") return 400;
  if (tag == "RpcInternalError") return 500;
  if (tag == "UnauthorizedError") return 401;
  if (tag == "ConflictError") return 409;
  if (tag == "SessionBusyError") return 409;
  if (tag == "ServiceUnavailableError") return 503;
  if (tag == "UnknownError") return 500;
  if (tag == "ProviderNotFoundError") return 404;
  if (tag == "IntegrationNotFoundError") return 404;
  if (tag == "IntegrationAttemptNotFoundError") return 404;
  if (tag == "IntegrationMethodNotFoundError") return 404;
  if (tag == "ProjectNotFoundError") return 404;
  if (tag == "FileNotFoundError") return 404;
  if (tag == "PluginNotFoundError") return 404;
  if (tag == "AgentNotFoundError") return 404;
  if (tag == "SessionNotFoundError") return 404;
  if (tag == "MessageNotFoundError") return 404;
  if (tag == "SkillNotFoundError") return 404;
  if (tag == "SkillLoadError") return 502;
  if (tag == "McpServerNotFoundError") return 404;
  if (tag == "CommandNotFoundError") return 404;
  if (tag == "CommandExecutionError") return 500;
  if (tag == "InvalidCursorError") return 400;
  if (tag == "PermissionNotFoundError") return 404;
  if (tag == "PermissionSavedNotFoundError") return 404;
  if (tag == "FormNotFoundError") return 404;
  if (tag == "FormAlreadySettledError") return 409;
  if (tag == "FormInvalidAnswerError") return 400;
  if (tag == "ForbiddenError") return 403;
  if (tag == "PtyNotFoundError") return 404;
  if (tag == "PtyFeatureUnsupportedError") return 501;
  if (tag == "ShellNotFoundError") return 404;
  if (tag == "ModelNotFoundError") return 404;
  if (tag == "UnsupportedModelError") return 422;
  if (tag == "ProviderRequestError") return 502;
  if (tag == "AutomationNotFoundError") return 404;
  if (tag == "VideoNotFoundError") return 404;
  if (tag == "BlobNotFoundError") return 404;
  if (tag == "ArtifactNotFoundError") return 404;
  if (tag == "MachineNotFoundError") return 404;
  if (tag == "PushDeviceNotFoundError") return 404;
  return std::nullopt;
}

}  // namespace lazycode::protocol

namespace lazycode::schema {

using lazycode::protocol::ApiErrorReason;

ApiErrorReason Codec<ApiErrorReason>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("_tag");
  if (type == "LocationNotFoundError") {
    auto location = fields.required<lazycode::schema::location::PublicRef>("location");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::LocationNotFoundError{std::move(location), std::move(message)};
  }
  if (type == "InvalidRequestError") {
    auto message = fields.required<std::string>("message");
    auto kind = fields.optional<std::string>("kind");
    auto field = fields.optional<std::string>("field");
    return lazycode::protocol::InvalidRequestError{std::move(message), std::move(kind), std::move(field)};
  }
  if (type == "RpcError") {
    auto typeValue = fields.required<std::string>("type");
    auto message = fields.required<std::string>("message");
    auto data = fields.optional<Json>("data");
    return lazycode::protocol::RpcError{std::move(typeValue), std::move(message), std::move(data)};
  }
  if (type == "RpcInternalError") {
    auto typeValue = fields.required<std::string>("type");
    if (typeValue != "rpc.internal" && typeValue != "rpc.invalid_output") fields.fail("type", "unexpected literal");
    auto message = fields.required<std::string>("message");
    auto data = fields.optional<Json>("data");
    return lazycode::protocol::RpcInternalError{std::move(typeValue), std::move(message), std::move(data)};
  }
  if (type == "UnauthorizedError") {
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::UnauthorizedError{std::move(message)};
  }
  if (type == "ConflictError") {
    auto message = fields.required<std::string>("message");
    auto resource = fields.optional<std::string>("resource");
    return lazycode::protocol::ConflictError{std::move(message), std::move(resource)};
  }
  if (type == "SessionBusyError") {
    auto sessionID = fields.required<std::string>("sessionID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::SessionBusyError{std::move(sessionID), std::move(message)};
  }
  if (type == "ServiceUnavailableError") {
    auto message = fields.required<std::string>("message");
    auto service = fields.optional<std::string>("service");
    return lazycode::protocol::ServiceUnavailableError{std::move(message), std::move(service)};
  }
  if (type == "UnknownError") {
    auto message = fields.required<std::string>("message");
    auto ref = fields.optional<std::string>("ref");
    return lazycode::protocol::UnknownError{std::move(message), std::move(ref)};
  }
  if (type == "ProviderNotFoundError") {
    auto providerID = fields.required<std::string>("providerID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ProviderNotFoundError{std::move(providerID), std::move(message)};
  }
  if (type == "IntegrationNotFoundError") {
    auto integrationID = fields.required<std::string>("integrationID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::IntegrationNotFoundError{std::move(integrationID), std::move(message)};
  }
  if (type == "IntegrationAttemptNotFoundError") {
    auto integrationID = fields.required<std::string>("integrationID");
    auto attemptID = fields.required<std::string>("attemptID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::IntegrationAttemptNotFoundError{std::move(integrationID), std::move(attemptID), std::move(message)};
  }
  if (type == "IntegrationMethodNotFoundError") {
    auto integrationID = fields.required<std::string>("integrationID");
    auto methodID = fields.required<std::string>("methodID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::IntegrationMethodNotFoundError{std::move(integrationID), std::move(methodID), std::move(message)};
  }
  if (type == "ProjectNotFoundError") {
    auto projectID = fields.required<std::string>("projectID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ProjectNotFoundError{std::move(projectID), std::move(message)};
  }
  if (type == "FileNotFoundError") {
    auto path = fields.required<std::string>("path");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::FileNotFoundError{std::move(path), std::move(message)};
  }
  if (type == "PluginNotFoundError") {
    auto pluginID = fields.required<std::string>("pluginID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PluginNotFoundError{std::move(pluginID), std::move(message)};
  }
  if (type == "AgentNotFoundError") {
    auto agentID = fields.required<std::string>("agentID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::AgentNotFoundError{std::move(agentID), std::move(message)};
  }
  if (type == "SessionNotFoundError") {
    auto sessionID = fields.required<std::string>("sessionID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::SessionNotFoundError{std::move(sessionID), std::move(message)};
  }
  if (type == "MessageNotFoundError") {
    auto sessionID = fields.required<std::string>("sessionID");
    auto messageID = fields.required<std::string>("messageID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::MessageNotFoundError{std::move(sessionID), std::move(messageID), std::move(message)};
  }
  if (type == "SkillNotFoundError") {
    auto skill = fields.required<std::string>("skill");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::SkillNotFoundError{std::move(skill), std::move(message)};
  }
  if (type == "SkillLoadError") {
    auto skill = fields.required<std::string>("skill");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::SkillLoadError{std::move(skill), std::move(message)};
  }
  if (type == "McpServerNotFoundError") {
    auto server = fields.required<std::string>("server");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::McpServerNotFoundError{std::move(server), std::move(message)};
  }
  if (type == "CommandNotFoundError") {
    auto command = fields.required<std::string>("command");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::CommandNotFoundError{std::move(command), std::move(message)};
  }
  if (type == "CommandExecutionError") {
    auto command = fields.required<std::string>("command");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::CommandExecutionError{std::move(command), std::move(message)};
  }
  if (type == "InvalidCursorError") {
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::InvalidCursorError{std::move(message)};
  }
  if (type == "PermissionNotFoundError") {
    auto requestID = fields.required<std::string>("requestID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PermissionNotFoundError{std::move(requestID), std::move(message)};
  }
  if (type == "PermissionSavedNotFoundError") {
    auto id = fields.required<std::string>("id");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PermissionSavedNotFoundError{std::move(id), std::move(message)};
  }
  if (type == "FormNotFoundError") {
    auto id = fields.required<std::string>("id");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::FormNotFoundError{std::move(id), std::move(message)};
  }
  if (type == "FormAlreadySettledError") {
    auto id = fields.required<std::string>("id");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::FormAlreadySettledError{std::move(id), std::move(message)};
  }
  if (type == "FormInvalidAnswerError") {
    auto id = fields.required<std::string>("id");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::FormInvalidAnswerError{std::move(id), std::move(message)};
  }
  if (type == "ForbiddenError") {
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ForbiddenError{std::move(message)};
  }
  if (type == "PtyNotFoundError") {
    auto ptyID = fields.required<std::string>("ptyID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PtyNotFoundError{std::move(ptyID), std::move(message)};
  }
  if (type == "PtyFeatureUnsupportedError") {
    auto feature = fields.required<std::string>("feature");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PtyFeatureUnsupportedError{std::move(feature), std::move(message)};
  }
  if (type == "ShellNotFoundError") {
    auto id = fields.required<std::string>("id");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ShellNotFoundError{std::move(id), std::move(message)};
  }
  if (type == "ModelNotFoundError") {
    auto providerID = fields.required<std::string>("providerID");
    auto modelID = fields.required<std::string>("modelID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ModelNotFoundError{std::move(providerID), std::move(modelID), std::move(message)};
  }
  if (type == "UnsupportedModelError") {
    auto providerID = fields.required<std::string>("providerID");
    auto modelID = fields.required<std::string>("modelID");
    auto capability = fields.required<std::string>("capability");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::UnsupportedModelError{std::move(providerID), std::move(modelID), std::move(capability), std::move(message)};
  }
  if (type == "ProviderRequestError") {
    auto providerID = fields.required<std::string>("providerID");
    auto reason = fields.required<std::string>("reason");
    if (reason != "authentication" && reason != "rate_limit" && reason != "content_filter" && reason != "invalid_request" && reason != "overloaded" && reason != "provider") fields.fail("reason", "unexpected literal");
    auto message = fields.required<std::string>("message");
    auto status = fields.optional<int>("status");
    auto retryAfterMs = fields.optional<int>("retryAfterMs");
    return lazycode::protocol::ProviderRequestError{std::move(providerID), std::move(reason), std::move(message), std::move(status), std::move(retryAfterMs)};
  }
  if (type == "AutomationNotFoundError") {
    auto automationID = fields.required<std::string>("automationID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::AutomationNotFoundError{std::move(automationID), std::move(message)};
  }
  if (type == "VideoNotFoundError") {
    auto videoID = fields.required<std::string>("videoID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::VideoNotFoundError{std::move(videoID), std::move(message)};
  }
  if (type == "BlobNotFoundError") {
    auto blobID = fields.required<std::string>("blobID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::BlobNotFoundError{std::move(blobID), std::move(message)};
  }
  if (type == "ArtifactNotFoundError") {
    auto artifactID = fields.required<std::string>("artifactID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::ArtifactNotFoundError{std::move(artifactID), std::move(message)};
  }
  if (type == "MachineNotFoundError") {
    auto machine = fields.required<std::string>("machine");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::MachineNotFoundError{std::move(machine), std::move(message)};
  }
  if (type == "PushDeviceNotFoundError") {
    auto deviceID = fields.required<std::string>("deviceID");
    auto message = fields.required<std::string>("message");
    return lazycode::protocol::PushDeviceNotFoundError{std::move(deviceID), std::move(message)};
  }
  fields.fail("_tag", "expected a known API error tag");
}

Json Codec<ApiErrorReason>::encode(const ApiErrorReason &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, lazycode::protocol::LocationNotFoundError>) {
          out["_tag"] = "LocationNotFoundError";
          out["location"] = encodeValue(item.location);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::InvalidRequestError>) {
          out["_tag"] = "InvalidRequestError";
          out["message"] = encodeValue(item.message);
          put(out, "kind", item.kind);
          put(out, "field", item.field);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::RpcError>) {
          out["_tag"] = "RpcError";
          out["type"] = encodeValue(item.type);
          out["message"] = encodeValue(item.message);
          put(out, "data", item.data);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::RpcInternalError>) {
          out["_tag"] = "RpcInternalError";
          out["type"] = encodeValue(item.type);
          out["message"] = encodeValue(item.message);
          put(out, "data", item.data);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::UnauthorizedError>) {
          out["_tag"] = "UnauthorizedError";
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ConflictError>) {
          out["_tag"] = "ConflictError";
          out["message"] = encodeValue(item.message);
          put(out, "resource", item.resource);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::SessionBusyError>) {
          out["_tag"] = "SessionBusyError";
          out["sessionID"] = encodeValue(item.sessionID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ServiceUnavailableError>) {
          out["_tag"] = "ServiceUnavailableError";
          out["message"] = encodeValue(item.message);
          put(out, "service", item.service);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::UnknownError>) {
          out["_tag"] = "UnknownError";
          out["message"] = encodeValue(item.message);
          put(out, "ref", item.ref);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ProviderNotFoundError>) {
          out["_tag"] = "ProviderNotFoundError";
          out["providerID"] = encodeValue(item.providerID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::IntegrationNotFoundError>) {
          out["_tag"] = "IntegrationNotFoundError";
          out["integrationID"] = encodeValue(item.integrationID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::IntegrationAttemptNotFoundError>) {
          out["_tag"] = "IntegrationAttemptNotFoundError";
          out["integrationID"] = encodeValue(item.integrationID);
          out["attemptID"] = encodeValue(item.attemptID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::IntegrationMethodNotFoundError>) {
          out["_tag"] = "IntegrationMethodNotFoundError";
          out["integrationID"] = encodeValue(item.integrationID);
          out["methodID"] = encodeValue(item.methodID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ProjectNotFoundError>) {
          out["_tag"] = "ProjectNotFoundError";
          out["projectID"] = encodeValue(item.projectID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::FileNotFoundError>) {
          out["_tag"] = "FileNotFoundError";
          out["path"] = encodeValue(item.path);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PluginNotFoundError>) {
          out["_tag"] = "PluginNotFoundError";
          out["pluginID"] = encodeValue(item.pluginID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::AgentNotFoundError>) {
          out["_tag"] = "AgentNotFoundError";
          out["agentID"] = encodeValue(item.agentID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::SessionNotFoundError>) {
          out["_tag"] = "SessionNotFoundError";
          out["sessionID"] = encodeValue(item.sessionID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::MessageNotFoundError>) {
          out["_tag"] = "MessageNotFoundError";
          out["sessionID"] = encodeValue(item.sessionID);
          out["messageID"] = encodeValue(item.messageID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::SkillNotFoundError>) {
          out["_tag"] = "SkillNotFoundError";
          out["skill"] = encodeValue(item.skill);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::SkillLoadError>) {
          out["_tag"] = "SkillLoadError";
          out["skill"] = encodeValue(item.skill);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::McpServerNotFoundError>) {
          out["_tag"] = "McpServerNotFoundError";
          out["server"] = encodeValue(item.server);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::CommandNotFoundError>) {
          out["_tag"] = "CommandNotFoundError";
          out["command"] = encodeValue(item.command);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::CommandExecutionError>) {
          out["_tag"] = "CommandExecutionError";
          out["command"] = encodeValue(item.command);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::InvalidCursorError>) {
          out["_tag"] = "InvalidCursorError";
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PermissionNotFoundError>) {
          out["_tag"] = "PermissionNotFoundError";
          out["requestID"] = encodeValue(item.requestID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PermissionSavedNotFoundError>) {
          out["_tag"] = "PermissionSavedNotFoundError";
          out["id"] = encodeValue(item.id);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::FormNotFoundError>) {
          out["_tag"] = "FormNotFoundError";
          out["id"] = encodeValue(item.id);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::FormAlreadySettledError>) {
          out["_tag"] = "FormAlreadySettledError";
          out["id"] = encodeValue(item.id);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::FormInvalidAnswerError>) {
          out["_tag"] = "FormInvalidAnswerError";
          out["id"] = encodeValue(item.id);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ForbiddenError>) {
          out["_tag"] = "ForbiddenError";
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PtyNotFoundError>) {
          out["_tag"] = "PtyNotFoundError";
          out["ptyID"] = encodeValue(item.ptyID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PtyFeatureUnsupportedError>) {
          out["_tag"] = "PtyFeatureUnsupportedError";
          out["feature"] = encodeValue(item.feature);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ShellNotFoundError>) {
          out["_tag"] = "ShellNotFoundError";
          out["id"] = encodeValue(item.id);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ModelNotFoundError>) {
          out["_tag"] = "ModelNotFoundError";
          out["providerID"] = encodeValue(item.providerID);
          out["modelID"] = encodeValue(item.modelID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::UnsupportedModelError>) {
          out["_tag"] = "UnsupportedModelError";
          out["providerID"] = encodeValue(item.providerID);
          out["modelID"] = encodeValue(item.modelID);
          out["capability"] = encodeValue(item.capability);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ProviderRequestError>) {
          out["_tag"] = "ProviderRequestError";
          out["providerID"] = encodeValue(item.providerID);
          out["reason"] = encodeValue(item.reason);
          out["message"] = encodeValue(item.message);
          put(out, "status", item.status);
          put(out, "retryAfterMs", item.retryAfterMs);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::AutomationNotFoundError>) {
          out["_tag"] = "AutomationNotFoundError";
          out["automationID"] = encodeValue(item.automationID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::VideoNotFoundError>) {
          out["_tag"] = "VideoNotFoundError";
          out["videoID"] = encodeValue(item.videoID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::BlobNotFoundError>) {
          out["_tag"] = "BlobNotFoundError";
          out["blobID"] = encodeValue(item.blobID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::ArtifactNotFoundError>) {
          out["_tag"] = "ArtifactNotFoundError";
          out["artifactID"] = encodeValue(item.artifactID);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::MachineNotFoundError>) {
          out["_tag"] = "MachineNotFoundError";
          out["machine"] = encodeValue(item.machine);
          out["message"] = encodeValue(item.message);
        }
        else if constexpr (std::is_same_v<T, lazycode::protocol::PushDeviceNotFoundError>) {
          out["_tag"] = "PushDeviceNotFoundError";
          out["deviceID"] = encodeValue(item.deviceID);
          out["message"] = encodeValue(item.message);
        }
        return out;
      },
      value);
}

}  // namespace lazycode::schema
