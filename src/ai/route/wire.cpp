#include "ai/route/wire.hpp"

#include <stdexcept>
#include <utility>

namespace lazycode::ai::route {

api::LanguageApi http(HttpInput input) {
  auto wire = std::make_shared<api::LanguageWire>();
  wire->protocol = std::move(input.protocol);
  wire->path = std::move(input.path.path);
  wire->headers = std::move(input.headers);
  if (input.transport) {
    wire->transport = std::move(*input.transport);
  } else if (input.framing) {
    wire->transport = transport::httpJson<std::string>({*input.framing}).transport;
  } else {
    throw std::invalid_argument("An HTTP API needs a transport or a framing");
  }

  api::LanguageApi out;
  out.name = std::move(input.name);
  out.host.nativeKeys = wire->protocol.nativeKeys;
  out.compact = input.compact;
  out.capabilities = input.capabilities ? input.capabilities->fixed : std::nullopt;
  out.wire = std::move(wire);
  return out;
}

}  // namespace lazycode::ai::route
