#pragma once

#include <functional>
#include <string>

#include "ai/schema/errors.hpp"

// The media route contract. It grows here as the media routes land; image
// sizing needs only the identity's name and failure constructor.
namespace lazycode::ai::route::media_protocol {

struct Identity {
  std::string id;
  std::string name;
  std::string provider;
  // The failure for a request the protocol cannot render.
  std::function<schema::AIError(const std::string &operation, const std::string &message)> unsupported;
};

Identity identity(std::string id, std::string name, std::string provider);

}  // namespace lazycode::ai::route::media_protocol
