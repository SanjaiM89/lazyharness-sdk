#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/simulation.hpp"

namespace lazycode::protocol::simulation::image {

// The image surface: a frontend that draws pixels. Coordinates and sizes in
// the core protocol are logical points.
inline constexpr std::string_view SURFACE = "image";

const std::vector<handshake::Capability> &capabilities();

// ui.captureImage: the frontend's frame as it drew it, width by height device
// pixels.
struct CapturedFrame {
  std::string format = "png";
  int width = 0;
  int height = 0;
  // Device pixels per logical point.
  double scale = 1;
  std::string data;

  bool operator==(const CapturedFrame &) const = default;
};

inline constexpr std::string_view FINISH_RECORDING_METHOD = "ui.recording.finish";

// ui.recording.finish: the encoded MP4's canonical path and optional exact
// wall-clock duration.
struct FinishRecordingResponse {
  std::string path;
  std::optional<double> durationMs;

  bool operator==(const FinishRecordingResponse &) const = default;
};

const RpcGroup &rpcs();

// One image-surface request: a JSON-RPC envelope with a surface method.
struct Request {
  std::optional<Id> id;
  std::string method;

  bool operator==(const Request &) const = default;
};

Request decodeRequest(const Json &value);

}  // namespace lazycode::protocol::simulation::image

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::simulation::image::Request> {
  static lazycode::protocol::simulation::image::Request decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::image::Request &value);
};

template <>
struct Codec<lazycode::protocol::simulation::image::CapturedFrame> {
  static lazycode::protocol::simulation::image::CapturedFrame decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::image::CapturedFrame &value);
};

template <>
struct Codec<lazycode::protocol::simulation::image::FinishRecordingResponse> {
  static lazycode::protocol::simulation::image::FinishRecordingResponse decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::image::FinishRecordingResponse &value);
};

}  // namespace lazycode::schema
