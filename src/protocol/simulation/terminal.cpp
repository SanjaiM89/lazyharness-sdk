#include "protocol/simulation/terminal.hpp"

namespace lazycode::protocol::simulation::terminal {

const std::vector<handshake::Capability> &capabilities() {
  static const std::vector<handshake::Capability> value = {
      "ui.capture",
      // The frontend records its terminal output; ui.recording.finish returns the timeline.
      "ui.recording.finish",
      // The recording timeline includes pointer events, in cells.
      "ui.recording.pointer",
  };
  return value;
}

const RpcGroup &rpcs() {
  static const RpcGroup value = {
      {"ui.capture", std::nullopt, "Terminal.CapturedFrame"},
      {"ui.recording.finish", std::nullopt, "Terminal.RecordingFinish"},
  };
  return value;
}

}  // namespace lazycode::protocol::simulation::terminal
