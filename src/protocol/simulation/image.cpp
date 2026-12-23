#include "protocol/simulation/image.hpp"

namespace lazycode::protocol::simulation::image {

const std::vector<handshake::Capability> &capabilities() {
  static const std::vector<handshake::Capability> value = {
      "ui.captureImage",
      // Native image recording; ui.recording.finish finishes it and returns the encoded MP4.
      "ui.recording.finish",
  };
  return value;
}

const RpcGroup &rpcs() {
  static const RpcGroup value = {
      {"ui.captureImage", std::nullopt, "Image.CapturedFrame"},
      {std::string(FINISH_RECORDING_METHOD), std::nullopt, "Image.FinishRecordingResponse"},
  };
  return value;
}

}  // namespace lazycode::protocol::simulation::image
