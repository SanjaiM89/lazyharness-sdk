#include "protocol/groups/voice.hpp"

namespace lazycode::protocol::groups {

Group makeVoiceGroup() {
  Group group{"server.voice", "voice", "Experimental server-brokered voice session routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/voice/models",
      .operationId = "experimental.voice.models",
      .summary = "List voice models",
      .description = "List supported voice models, their transports, and whether the server has a usable API "
                     "key for each provider.",
      .tags = {"voice"},
      .success = "VoiceModelsResponse",
      .errors = {"ServiceUnavailableError", "LocationNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/voice/session",
      .operationId = "experimental.voice.session",
      .summary = "Create voice session",
      .description = "Create a server-brokered voice session using the server's configured provider "
                     "credentials and return the WebRTC SDP answer or WebSocket ephemeral token.",
      .tags = {"voice"},
      .requestBody = "VoiceSessionRequest",
      .success = "VoiceSessionResponse",
      .errors = {"InvalidRequestError", "ServiceUnavailableError", "LocationNotFoundError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
