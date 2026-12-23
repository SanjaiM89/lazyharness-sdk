#include "ai/route/media_protocol.hpp"

#include <utility>

#include "ai/utils/provider_codes.hpp"

namespace lazycode::ai::route::media_protocol {

Identity identity(std::string id, std::string name, std::string provider) {
  Identity out;
  out.id = std::move(id);
  out.name = std::move(name);
  out.provider = std::move(provider);
  out.unsupported = [route = out.id, providerID = out.provider](const std::string &operation,
                                                              const std::string &message) {
    schema::Unsupported reason;
    reason.message = message;
    reason.operation = operation;
    reason.provider = providerID;
    reason.route = route;
    return schema::AIError{reason, std::nullopt};
  };
  return out;
}

}  // namespace lazycode::ai::route::media_protocol
