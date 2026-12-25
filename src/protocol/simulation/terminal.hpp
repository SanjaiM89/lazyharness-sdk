#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/simulation.hpp"

namespace lazycode::protocol::simulation::terminal {

// The terminal surface: a frontend that draws cells (the OpenCode TUI).
// Coordinates and sizes in the core protocol are cells. A ui endpoint whose
// handshake declares no surface is a terminal.
inline constexpr std::string_view SURFACE = "terminal";

const std::vector<handshake::Capability> &capabilities();

using Color = std::array<double, 4>;

struct CapturedImage {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  double pixelWidth = 0;
  double pixelHeight = 0;
  std::string rgba;

  bool operator==(const CapturedImage &) const = default;
};

struct Span {
  std::string text;
  Color fg{};
  Color bg{};
  double attributes = 0;
  double width = 0;

  bool operator==(const Span &) const = default;
};

struct Line {
  std::vector<Span> spans;

  bool operator==(const Line &) const = default;
};

// ui.capture: the frontend's cells, with any images drawn over them.
struct CapturedFrame {
  double cols = 0;
  double rows = 0;
  std::array<double, 2> cursor{};
  std::vector<Line> lines;
  std::optional<std::vector<CapturedImage>> images;

  bool operator==(const CapturedFrame &) const = default;
};

// ui.recording.finish: the path of the finished terminal output timeline.
using RecordingFinish = std::string;

const RpcGroup &rpcs();

// One terminal-surface request: a JSON-RPC envelope with a surface method.
struct Request {
  std::optional<Id> id;
  std::string method;

  bool operator==(const Request &) const = default;
};

Request decodeRequest(const Json &value);

}  // namespace lazycode::protocol::simulation::terminal

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::simulation::terminal::Request> {
  static lazycode::protocol::simulation::terminal::Request decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::terminal::Request &value);
};

template <>
struct Codec<lazycode::protocol::simulation::terminal::CapturedImage> {
  static lazycode::protocol::simulation::terminal::CapturedImage decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::terminal::CapturedImage &value);
};

template <>
struct Codec<lazycode::protocol::simulation::terminal::Span> {
  static lazycode::protocol::simulation::terminal::Span decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::terminal::Span &value);
};

template <>
struct Codec<lazycode::protocol::simulation::terminal::Line> {
  static lazycode::protocol::simulation::terminal::Line decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::terminal::Line &value);
};

template <>
struct Codec<lazycode::protocol::simulation::terminal::CapturedFrame> {
  static lazycode::protocol::simulation::terminal::CapturedFrame decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::terminal::CapturedFrame &value);
};

}  // namespace lazycode::schema
