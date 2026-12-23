#include "ai/route/transport/websocket_channel.hpp"

#include <utility>

namespace lazycode::ai::route::transport {

ChannelObservation ChannelObservation::ofFrame(std::string frame) {
  ChannelObservation out;
  out.type = Type::frame;
  out.frame = std::move(frame);
  return out;
}

ChannelObservation ChannelObservation::completed(std::string frame,
                                                 std::optional<ChannelCheckpoint> checkpoint) {
  ChannelObservation out;
  out.type = Type::completed;
  out.frame = std::move(frame);
  out.checkpoint = std::move(checkpoint);
  return out;
}

ChannelObservation ChannelObservation::incomplete(std::string frame) {
  ChannelObservation out;
  out.type = Type::incomplete;
  out.frame = std::move(frame);
  return out;
}

ChannelObservation ChannelObservation::providerFailure(schema::AIError error) {
  ChannelObservation out;
  out.type = Type::providerFailure;
  out.error = std::move(error);
  return out;
}

ChannelObservation ChannelObservation::rejected(schema::AIError error, Recovery recovery) {
  ChannelObservation out;
  out.type = Type::rejected;
  out.error = std::move(error);
  out.recovery = recovery;
  return out;
}

}  // namespace lazycode::ai::route::transport
